#pragma once

/** 串口控制台（USART1 115200 8N1）：TX 阻塞发送；RX 走中断 + 128B 环形缓冲，主循环取用。 */

void yjr_console_init(void); /* 使能 USART1 RX 中断（环形缓冲） */
void yjr_console_rx_isr(void);
void yjr_console_putc(char c);
int yjr_console_getc(void); /* 无数据返回 -1 */
