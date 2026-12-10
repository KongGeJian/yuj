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

esp_err_t yjc_motor_init(void);

/**
 * 逻辑强度 0–100（%），0 = 停。
 * 非零值映射到 [MOTOR_DEADZONE_PCT, 100]：偏心马达存在启动死区，低占空比
 * 不转或仅嗡嗡响。死区值待实测标定（见 todo 首件“马达死区”项）。
 */
esp_err_t motor_set_speed(uint8_t percent);

/** 死区（逻辑 1% 对应的物理占空比下限），供上层了解映射。 */
#define MOTOR_DEADZONE_PCT 35

#ifdef __cplusplus
}
#endif
