#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 状态灯 HAL：WS2812B ×1（GPIO48，RMT 发送 GRB）。
 * 只提供设色接口；闪烁/呼吸等效果归上层。
 */

esp_err_t core_led_init(void);

/** 设置 RGB（0–255），发一帧后立即生效。 */
esp_err_t led_set_rgb(uint8_t r, uint8_t g, uint8_t b);

/** 熄灭。 */
esp_err_t led_off(void);

#ifdef __cplusplus
}
#endif
