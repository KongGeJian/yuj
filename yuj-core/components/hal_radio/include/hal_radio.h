#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 射频 HAL：nRF24（SPI3 专用，E01 模块）。
 * bring-up 阶段只做总线初始化与寄存器自检；链路调度在 svc_link（后续段实现）。
 */

esp_err_t core_radio_init(void);

/**
 * 读 STATUS(0x07) 与 CONFIG(0x00) 寄存器，验证 SPI 通路。
 * 两者同时为 0x00/0xFF 视为异常（返回 ESP_ERR_INVALID_RESPONSE）。
 */
esp_err_t radio_selftest(uint8_t *status, uint8_t *config);

#ifdef __cplusplus
}
#endif
