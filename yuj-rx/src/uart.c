#include "uart.h"

#include "rx_hw.h"

void yjr_uart_init(void)
{
    RCC_APB2ENR |= RCC_APB2ENR_USART1EN | RCC_APB2ENR_IOPAEN;
    rx_gpio_cfg(GPIOA, 9u, 0x3u, 0x3u);  /* TX 复用推挽 50MHz */
    rx_gpio_cfg(GPIOA, 10u, 0x1u, 0x0u); /* RX 浮空输入 */
    USART1->BRR = 625u;                  /* 72MHz / 115200 */
    USART1->CR1 = (1u << 13) | (1u << 3) | (1u << 2); /* UE | TE | RE */
}

void yjr_uart_putc(char c)
{
    while ((USART1->SR & (1u << 7)) == 0u) {
    }
    USART1->DR = (uint32_t)(uint8_t)c;
}

int yjr_uart_getc(void)
{
    if ((USART1->SR & (1u << 5)) == 0u) {
        return -1;
    }
    return (int)(USART1->DR & 0xFFu);
}
