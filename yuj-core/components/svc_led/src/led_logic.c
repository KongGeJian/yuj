#include "led_logic.h"

#include <stddef.h>

typedef enum {
    LED_MODE_STEADY = 0,
    LED_MODE_BLINK,
    LED_MODE_BREATHE,
} led_mode_t;

typedef struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    led_mode_t mode;
    uint16_t period_ms;
} led_pattern_t;

/* 亮度上限（0–255）：Logo 背光/状态灯不刺眼 */
static const uint8_t k_brightness[YJC_LED_BRI_COUNT] = {16, 32, 64};

/* 状态 → 颜色/效果表；优先级见 yjc_led_resolve_state()。 */
static const led_pattern_t k_patterns[] = {
    [YJC_LED_STATE_FAULT] = {255, 0, 0, LED_MODE_BLINK, 250},     /* 4Hz */
    [YJC_LED_STATE_CRITICAL] = {255, 0, 0, LED_MODE_BLINK, 1000}, /* 1Hz */
    [YJC_LED_STATE_LOW] = {255, 128, 0, LED_MODE_BREATHE, 1600},  /* 橙黄 */
    [YJC_LED_STATE_BINDING] = {0, 64, 255, LED_MODE_BLINK, 250},  /* 4Hz */
    [YJC_LED_STATE_LINK_UP] = {0, 255, 0, LED_MODE_STEADY, 0},    /* 常绿 */
    [YJC_LED_STATE_SEARCH] = {0, 64, 255, LED_MODE_BREATHE, 2000},/* 蓝呼吸 */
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
    uint32_t factor = k_brightness[bri];

    if (p->mode == LED_MODE_BLINK) {
        if ((elapsed_ms % p->period_ms) >= (p->period_ms / 2u)) {
            return 0u;
        }
    } else if (p->mode == LED_MODE_BREATHE) {
        uint32_t phase = elapsed_ms % p->period_ms;
        uint32_t half = p->period_ms / 2u;
        uint32_t tri = (phase < half) ? (phase * 2u) : ((p->period_ms - phase) * 2u);
        factor = factor * tri / p->period_ms;
    }

    uint8_t r = (uint8_t)((uint32_t)p->r * factor / 255u);
    uint8_t g = (uint8_t)((uint32_t)p->g * factor / 255u);
    uint8_t b = (uint8_t)((uint32_t)p->b * factor / 255u);
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
}
