#include "console.h"

#include "usart.h"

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

int yjr_console_getc(void)
{
    uint8_t c = 0;
    if (HAL_UART_Receive(&huart1, &c, 1u, 0u) != HAL_OK) {
        return -1;
    }
    return (int)c;
}
