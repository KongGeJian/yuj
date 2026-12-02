#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 震动马达 HAL：AO3400A 低边驱动 + LEDC PWM（20kHz，10bit）。
 * 只提供占空比接口；震动模式/低电报警节奏归上层。
 */

esp_err_t core_motor_init(void);

/** 0–100（%），0 = 停。 */
esp_err_t motor_set_speed(uint8_t percent);

#ifdef __cplusplus
}
#endif
