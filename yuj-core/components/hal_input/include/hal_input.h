#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 采样 HAL：ADS7828（I2C0，0x48，外部 REF = 3.3V 摇杆轨，比率测量）。
 * CH0–3 摇杆、CH4–5 旋钮、CH6–7 模拟扳机预留；本 HAL 只出原始码值。
 */

#define INPUT_ADC_CHANNELS 8

esp_err_t core_input_init(void);

/** 读单通道原始码值（12bit，CH0–7）。 */
esp_err_t input_read_raw(uint8_t channel, uint16_t *raw);

/** 读全部 8 通道。 */
esp_err_t input_read_all(uint16_t raw[INPUT_ADC_CHANNELS]);

#ifdef __cplusplus
}
#endif
