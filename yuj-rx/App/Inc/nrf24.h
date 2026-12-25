#pragma once

#include <stdbool.h>
#include <stdint.h>

/* nRF24L01+ 裸机驱动：SPI1 主机模式（9MHz），阻塞式寄存器读写。
 * 调用上下文：主循环，不可在中断中调用。 */

void yjr_nrf24_init(void);
uint8_t yjr_nrf24_status(void);
uint8_t yjr_nrf24_read_reg(uint8_t reg);
void yjr_nrf24_selftest(uint8_t *status, uint8_t *config, uint8_t *rf_ch);

void yjr_nrf24_write_reg(uint8_t reg, uint8_t v);
void yjr_nrf24_write_buf(uint8_t reg, const uint8_t *buf, uint8_t len);
void yjr_nrf24_read_buf(uint8_t reg, uint8_t *buf, uint8_t len);
void yjr_nrf24_flush(uint8_t flush_cmd);
void yjr_nrf24_mode_tx(void);
void yjr_nrf24_mode_rx(void);
void yjr_nrf24_config(const uint8_t addr[5], uint8_t channel);
/* 切信道须先 CE 低进入待机（nRF24 规定 CE 高时禁改 RF_CH） */
void yjr_nrf24_set_channel(uint8_t ch);
void yjr_nrf24_ce_low(void);
/* PTX 单包发送。timeout_us 必须大于 payload 空中时间（5B≈0.45ms、19B≈1.0ms）；
 * 调用者负责发送后切回 PRX（yjr_nrf24_mode_rx）。 */
bool yjr_nrf24_send(const uint8_t *buf, uint8_t len, uint32_t timeout_us);
bool yjr_nrf24_rx_ready(void);
bool yjr_nrf24_get_payload(uint8_t *buf, uint8_t len);
