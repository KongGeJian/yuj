#include "console.h"

#include "main.h"

void yjr_console_putc(char c)
{
    (void)HAL_UART_Transmit(&huart1, (uint8_t *)&c, 1u, 10u);
}

int yjr_console_getc(void)
{
    uint8_t c = 0;
    if (HAL_UART_Receive(&huart1, &c, 1u, 0u) != HAL_OK) {
        return -1;
    }
    return (int)c;
}
