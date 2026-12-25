#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 射频 HAL：nRF24（SPI3 专用，E01 模块）。
 * 收发已实现（P3）：radio_tx 单包发送、radio_rx PRX 窗口接收；调度在 svc_link。
 */

esp_err_t yjc_radio_init(void);

/**
 * 读 STATUS(0x07) 与 CONFIG(0x00) 寄存器，验证 SPI 通路。
 * 两者同时为 0x00/0xFF 视为异常（返回 ESP_ERR_INVALID_RESPONSE）。
 */
esp_err_t radio_selftest(uint8_t *status, uint8_t *config);

/*
 * 链路参数配置：5 字节地址 + 信道（0..125）+ 接收载荷宽度（250kbps / 0dBm / CRC 2 字节）。
 * rx_width = 本端接收载荷宽度（心跳帧 5B，由 svc_link 传入）。
 */
esp_err_t radio_config(const uint8_t addr[5], uint8_t channel, uint8_t rx_width);

/* 切信道（0x05）；跳频用，只写 RF_CH，不动其他配置。内部保证写前 CE 为低。 */
esp_err_t radio_set_channel(uint8_t channel);

/* PTX 单包发送，≤1.2ms（19B@250kbps）超时；返回 ESP_ERR_TIMEOUT 表示 MAX_RT 或等待超时。 */
esp_err_t radio_tx(const uint8_t *buf, uint8_t len);

/*
 * PRX 窗口接收：CE 拉高等待 RX_DR，timeout_us 内无包返回 ESP_ERR_TIMEOUT。
 * max_len 必须等于本端 RX_PW_P0 配置宽度（core=心跳宽度）；
 * 无包或出错返回时 *got_len = 0。
 */
esp_err_t radio_rx(uint8_t *buf, uint8_t max_len, uint32_t timeout_us, uint8_t *got_len);

/* 读 STATUS(0x07) 原始值（命令 0xFF 的第一个 MISO 字节）。 */
uint8_t radio_status(void);

#ifdef __cplusplus
}
#endif
