#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 电源 HAL：电池电压采样（S3 ADC1_CH0 / GPIO1，68K/15K 分压）。
 * 单点校准与电量估算策略归上层（见 pcb.md §2.3.2 / todo §1.4）。
 */

esp_err_t core_power_init(void);

/** 原始 ADC 读数（12bit）。 */
esp_err_t power_read_battery_raw(int *raw);

/** 电池电压（mV），已按分压比还原；未做单点校准。 */
esp_err_t power_read_battery_mv(int *battery_mv);

#ifdef __cplusplus
}
#endif
