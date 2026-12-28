#pragma once

/** 日志/调试串口（USART1 115200 8N1）：
 *  - TX 阻塞输出：LOGI 日志与 CLI 逐字符输出（同一串口，printf 经 __io_putchar 同路）
 *  - RX 中断 + 128B 环形缓冲：供 CLI 读取输入
 */

/** 类似 ESP_LOGI：输出 `I (<uptime_ms>) <tag>: <message>\r\n`（自动换行，单行截断约 160B）。 */
#define LOGI(tag, fmt, ...) yjr_log_i((tag), (fmt), ##__VA_ARGS__)

void yjr_log_init(void); /* 使能 USART1 RX 中断（环形缓冲） */
void yjr_log_rx_isr(void);
void yjr_log_putc(char c);
int yjr_log_getc(void); /* 无数据返回 -1 */
void yjr_log_i(const char *tag, const char *fmt, ...);
