#include "log.h"

#include <stdarg.h>
#include <stdio.h>

#include "timebase.h"
#include "usart.h"
#include "yjr_irq.h"

#include "main.h"

#define YJR_LOG_LINE_MAX 160u
#define YJR_LOG_RX_RING  128u
#define YJR_LOG_TX_RING  1024u

/* CubeMX 生成版 syscalls.c 的 _write 会调用此弱符号；保持实现唯一 */
int __io_putchar(int ch)
{
    yjr_log_putc((char)ch);
    return ch;
}

/* ---- TX：中断驱动的环形缓冲（主循环只入环，不等待发送完成） ---- */
static volatile uint8_t s_tx_ring[YJR_LOG_TX_RING];
static volatile uint16_t s_tx_head;
static volatile uint16_t s_tx_tail;

void yjr_log_putc(char c)
{
    uint16_t head = s_tx_head;
    uint16_t next = (uint16_t)((head + 1u) % YJR_LOG_TX_RING);
    while (next == s_tx_tail) {
        /* 环满：仅输出突发超过 1KB 时短暂等待 ISR 排空 */
        next = (uint16_t)((s_tx_head + 1u) % YJR_LOG_TX_RING);
        head = s_tx_head;
    }
    s_tx_ring[head] = (uint8_t)c;
    uint32_t primask = yjr_irq_save();
    s_tx_head = next;
    __HAL_UART_ENABLE_IT(&huart1, UART_IT_TXE);
    yjr_irq_restore(primask);
}

static void log_puts(const char *s)
{
    while (*s != '\0') {
        yjr_log_putc(*s++);
    }
}

void yjr_log_i(const char *tag, const char *fmt, ...)
{
    char line[YJR_LOG_LINE_MAX];
    int n = snprintf(line, sizeof line, "I (%lu) %s: ", (unsigned long)yjr_ms_now(), tag);
    size_t off = (n > 0 && (size_t)n < sizeof line) ? (size_t)n : sizeof line - 1u;

    va_list ap;
    va_start(ap, fmt);
    if (off < sizeof line - 1u) {
        (void)vsnprintf(line + off, sizeof line - off, fmt, ap);
    }
    va_end(ap);

    log_puts(line);
    yjr_log_putc('\r');
    yjr_log_putc('\n');
}

void yjr_log_flush(void)
{
    while (s_tx_tail != s_tx_head) {
    }
    while ((huart1.Instance->SR & USART_SR_TC) == 0u) {
    }
}

/* ---- RX：中断 + 环形缓冲 ---- */
static volatile uint8_t s_rx_ring[YJR_LOG_RX_RING];
static volatile uint16_t s_rx_head;
static volatile uint16_t s_rx_tail;

void yjr_log_init(void)
{
    __HAL_UART_ENABLE_IT(&huart1, UART_IT_RXNE);
    HAL_NVIC_SetPriority(USART1_IRQn, 2u, 0u);
    HAL_NVIC_EnableIRQ(USART1_IRQn);
}

/* USART1 中断入口调用（ISR）：RX 入环（顺带清 ORE）；TXE 时从 TX 环取一字节发送。 */
void yjr_log_isr(void)
{
    USART_TypeDef *u = huart1.Instance;
    uint32_t sr = u->SR;
    if ((sr & (USART_SR_RXNE | USART_SR_ORE)) != 0u) {
        uint8_t data = (uint8_t)(u->DR & 0xFFu);
        if ((sr & USART_SR_RXNE) != 0u) {
            uint16_t next = (uint16_t)((s_rx_head + 1u) % YJR_LOG_RX_RING);
            if (next != s_rx_tail) { /* 环满则丢弃最新字节 */
                s_rx_ring[s_rx_head] = data;
                s_rx_head = next;
            }
        }
    }
    if ((u->CR1 & USART_CR1_TXEIE) != 0u && (sr & USART_SR_TXE) != 0u) {
        if (s_tx_tail != s_tx_head) {
            u->DR = s_tx_ring[s_tx_tail];
            s_tx_tail = (uint16_t)((s_tx_tail + 1u) % YJR_LOG_TX_RING);
        } else {
            u->CR1 &= (uint16_t)~USART_CR1_TXEIE;
        }
    }
}

int yjr_log_getc(void)
{
    if (s_rx_tail == s_rx_head) {
        return -1;
    }
    uint8_t c = s_rx_ring[s_rx_tail];
    s_rx_tail = (uint16_t)((s_rx_tail + 1u) % YJR_LOG_RX_RING);
    return (int)c;
}
