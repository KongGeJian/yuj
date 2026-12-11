#pragma once

/** 串口控制台（USART1 115200 8N1）：阻塞轮询收发，仅主循环调用。 */

void yjr_console_putc(char c);
int yjr_console_getc(void); /* 无数据返回 -1 */
