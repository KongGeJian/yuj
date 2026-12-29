#include "led_logic.h"

#include <stddef.h>

/* 基准模式：状态只由「颜色 + 基准模式」组合，不在状态里散落周期/曲线参数。 */
typedef enum {
    LED_MODE_BLINK_4HZ = 0, /* 4Hz 快闪：250ms 周期，亮/灭各半 */
    LED_MODE_BLINK_1HZ,     /* 1Hz 慢闪：1000ms 周期，亮/灭各半 */
    LED_MODE_BREATHE_2S,    /* 2s 慢呼吸：2000ms 周期，三角波 */
    LED_MODE_BREATHE_1S,    /* 1s 快呼吸：1000ms 周期，三角波 */
    LED_MODE_COUNT
} led_mode_t;

typedef enum {
    LED_EFFECT_BLINK = 0,
    LED_EFFECT_BREATHE,
} led_effect_t;

typedef struct {
    led_effect_t effect;
    uint16_t period_ms;
} led_mode_spec_t;

typedef struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    led_mode_t mode;
} led_pattern_t;

/* 亮度上限（0–255）：Logo 背光/状态灯不刺眼 */
static const uint8_t k_brightness[YJC_LED_BRI_COUNT] = {16, 32, 64};

static const led_mode_spec_t k_modes[LED_MODE_COUNT] = {
    [LED_MODE_BLINK_4HZ] = {LED_EFFECT_BLINK, 250u},
    [LED_MODE_BLINK_1HZ] = {LED_EFFECT_BLINK, 1000u},
    [LED_MODE_BREATHE_2S] = {LED_EFFECT_BREATHE, 2000u},
    [LED_MODE_BREATHE_1S] = {LED_EFFECT_BREATHE, 1000u},
};

/* 状态 → 颜色 + 基准模式；优先级见 yjc_led_resolve_state()。 */
static const led_pattern_t k_patterns[] = {
    [YJC_LED_STATE_FAULT] = {255, 0, 0, LED_MODE_BLINK_4HZ},     /* 红 4Hz 快闪 */
    [YJC_LED_STATE_CRITICAL] = {255, 0, 0, LED_MODE_BREATHE_1S}, /* 红 1s 快呼吸 */
    [YJC_LED_STATE_LOW] = {255, 128, 0, LED_MODE_BREATHE_2S},    /* 橙黄 2s 慢呼吸 */
    [YJC_LED_STATE_BINDING] = {0, 64, 255, LED_MODE_BLINK_4HZ},  /* 蓝 4Hz 快闪 */
    [YJC_LED_STATE_LINK_UP] = {0, 255, 0, LED_MODE_BREATHE_1S},  /* 绿 1s 快呼吸 */
    [YJC_LED_STATE_SEARCH] = {0, 64, 255, LED_MODE_BREATHE_2S},  /* 蓝 2s 慢呼吸 */
};

yjc_led_state_t yjc_led_resolve_state(const yjc_led_inputs_t *in)
{
    if (in == NULL) {
        return YJC_LED_STATE_SEARCH;
    }
    if (!in->input_healthy) {
        return YJC_LED_STATE_FAULT;
    }
    if (in->battery_critical) {
        return YJC_LED_STATE_CRITICAL;
    }
    if (in->battery_low) {
        return YJC_LED_STATE_LOW;
    }
    if (in->binding) {
        return YJC_LED_STATE_BINDING;
    }
    if (in->link_up) {
        return YJC_LED_STATE_LINK_UP;
    }
    return YJC_LED_STATE_SEARCH;
}

uint32_t yjc_led_effect_rgb(yjc_led_state_t state, yjc_led_brightness_t bri, uint32_t elapsed_ms, bool enabled)
{
    if (!enabled || (unsigned)state >= sizeof(k_patterns) / sizeof(k_patterns[0]) ||
        (unsigned)bri >= YJC_LED_BRI_COUNT) {
        return 0u;
    }

    const led_pattern_t *p = &k_patterns[state];
    const led_mode_spec_t *m = &k_modes[p->mode];
    uint32_t factor = k_brightness[bri];

    if (m->effect == LED_EFFECT_BLINK) {
        if ((elapsed_ms % m->period_ms) >= (m->period_ms / 2u)) {
            return 0u;
        }
    } else {
        uint32_t phase = elapsed_ms % m->period_ms;
        uint32_t half = m->period_ms / 2u;
        uint32_t tri = (phase < half) ? (phase * 2u) : ((m->period_ms - phase) * 2u);
        factor = factor * tri / m->period_ms;
    }

    uint8_t r = (uint8_t)((uint32_t)p->r * factor / 255u);
    uint8_t g = (uint8_t)((uint32_t)p->g * factor / 255u);
    uint8_t b = (uint8_t)((uint32_t)p->b * factor / 255u);
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
}
