#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "svc_led_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool input_healthy;
    bool battery_low;
    bool battery_critical;
    bool link_up;
    bool binding;
} yjc_led_inputs_t;

yjc_led_state_t yjc_led_resolve_state(const yjc_led_inputs_t *in);

/** 计算某状态在 elapsed_ms 时刻的输出颜色，返回 0xRRGGBB；未使能为 0。 */
uint32_t yjc_led_effect_rgb(yjc_led_state_t state, yjc_led_brightness_t bri, uint32_t elapsed_ms, bool enabled);

#ifdef __cplusplus
}
#endif
