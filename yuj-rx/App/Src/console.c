#include "console.h"

#include "usart.h"

#include "main.h"

/* CubeMX 生成版 syscalls.c 的 _write 会调用此弱符号；保持实现唯一 */
int __io_putchar(int ch)
{
    char c = (char)ch;
    (void)HAL_UART_Transmit(&huart1, (uint8_t *)&c, 1u, 10u);
    return ch;
}

void yjr_console_putc(char c)
{
    (void)__io_putchar((int)(unsigned char)c);
}

/* RX：中断 + 环形缓冲。轮询 HAL_UART_Receive(0ms) 无缓冲，主循环打印/命令期间
 * 到达的字节会因无 FIFO 溢出丢失；ISR 只读 DR 入环，主循环取用。 */
#define YJR_CONSOLE_RX_RING 128u

static volatile uint8_t s_rx_ring[YJR_CONSOLE_RX_RING];
static volatile uint16_t s_rx_head;
static volatile uint16_t s_rx_tail;

void yjr_console_init(void)
{
    __HAL_UART_ENABLE_IT(&huart1, UART_IT_RXNE);
    HAL_NVIC_SetPriority(USART1_IRQn, 2u, 0u);
    HAL_NVIC_EnableIRQ(USART1_IRQn);
}

/* USART1 中断入口调用（ISR）：先读 SR 再读 DR，可清 ORE；只做入环，不打印。 */
void yjr_console_rx_isr(void)
{
    USART_TypeDef *u = huart1.Instance;
    uint32_t sr = u->SR;
    if ((sr & (USART_SR_RXNE | USART_SR_ORE)) != 0u) {
        uint8_t data = (uint8_t)(u->DR & 0xFFu);
        if ((sr & USART_SR_RXNE) != 0u) {
            uint16_t next = (uint16_t)((s_rx_head + 1u) % YJR_CONSOLE_RX_RING);
            if (next != s_rx_tail) { /* 环满则丢弃最新字节 */
                s_rx_ring[s_rx_head] = data;
                s_rx_head = next;
            }
        }
    }
}

int yjr_console_getc(void)
{
    if (s_rx_tail == s_rx_head) {
        return -1;
    }
    uint8_t c = s_rx_ring[s_rx_tail];
    s_rx_tail = (uint16_t)((s_rx_tail + 1u) % YJR_CONSOLE_RX_RING);
    return (int)c;
}
