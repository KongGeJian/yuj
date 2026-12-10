#pragma once

#include <stdint.h>

/* nRF24L01+ 裸机驱动：SPI1 主机模式（9MHz），阻塞式寄存器读写。
 * 调用上下文：主循环，不可在中断中调用。 */

void yjr_nrf24_init(void);
uint8_t yjr_nrf24_status(void);
uint8_t yjr_nrf24_read_reg(uint8_t reg);
void yjr_nrf24_selftest(uint8_t *status, uint8_t *config, uint8_t *rf_ch);
