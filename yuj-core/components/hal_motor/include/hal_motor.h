#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 震动马达 HAL：AO3400A 低边驱动 + LEDC PWM（20kHz，10bit）。
 * 提供占空比与脉冲串播放原语；业务模式/提示策略归 svc_feedback。
 */

esp_err_t yjc_motor_init(void);

/**
 * 逻辑强度 0–100（%），0 = 停。
 * 非零值映射到 [MOTOR_DEADZONE_PCT, 100]：偏心马达存在启动死区，低占空比
 * 不转或仅嗡嗡响。首板信号发生器实测 16% 可启转，留余量取 20%。
 */
esp_err_t motor_set_speed(uint8_t percent);

/** 按逻辑强度震动 pulse_ms、间隔 gap_ms 重复 count 次（阻塞）。 */
esp_err_t motor_pulse_train(uint8_t percent, uint32_t pulse_ms, uint32_t gap_ms, uint32_t count);

/** 死区（逻辑 1% 对应的物理占空比下限），供上层了解映射。 */
#define MOTOR_DEADZONE_PCT 20

#ifdef __cplusplus
}
#endif
