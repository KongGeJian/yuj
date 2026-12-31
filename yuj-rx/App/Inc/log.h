#pragma once

/** 日志/调试串口（USART1 115200 8N1）：
 *  - TX：中断驱动的环形缓冲（非阻塞，避免 printf/日志阻塞主循环导致 250Hz 链路失步）
 *  - RX：中断 + 128B 环形缓冲，供 CLI 读取输入
 *  - LOGI：类 ESP_LOGI 日志宏
 */

/** 类似 ESP_LOGI：输出 `I (<uptime_ms>) <tag>: <message>\r\n`（自动换行，单行截断约 160B）。 */
#define LOGI(tag, fmt, ...) yjr_log_i((tag), (fmt), ##__VA_ARGS__)

void yjr_log_init(void); /* 使能 USART1 RX/TX 中断（环形缓冲） */
void yjr_log_isr(void);  /* USART1 中断入口（RX 入环 + TX 出环） */
void yjr_log_putc(char c);
int yjr_log_getc(void); /* 无数据返回 -1 */
void yjr_log_i(const char *tag, const char *fmt, ...);

/** 等待 TX 缓冲全部发出（复位前等少数需要保证日志/提示已发出的场景调用）。 */
void yjr_log_flush(void);
