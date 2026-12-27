#pragma once

/** 串口调试 CLI（USART1 115200 8N1）：TX 阻塞发送；RX 走中断 + 128B 环形缓冲，主循环取用。 */

void yjr_cli_init(void); /* 使能 USART1 RX 中断（环形缓冲） */
void yjr_cli_rx_isr(void);
void yjr_cli_putc(char c);
int yjr_cli_getc(void); /* 无数据返回 -1 */
