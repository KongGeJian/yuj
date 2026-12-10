#include <stdio.h>

#include "clk.h"
#include "iwdg.h"
#include "rx_hw.h"
#include "uart.h"

void SysTick_Handler(void)
{
    yjr_g_ms++;
}

static void led_init(void)
{
    RCC_APB2ENR |= RCC_APB2ENR_IOPCEN;
    rx_gpio_cfg(GPIOC, 13u, 0x2u, 0x2u); /* 推挽 2MHz，低有效 */
    GPIOC->BSRR = (1u << 13);           /* 熄 */
}

int main(void)
{
    yjr_clk_init_72mhz();
    led_init();
    yjr_uart_init();
    setvbuf(stdout, NULL, _IONBF, 0); /* nano+nosys 默认全缓冲 */
    yjr_systick_init_1ms();

    printf("\r\nyuj-rx boot: 72MHz, build %s %s\r\n", __DATE__, __TIME__);
    yjr_iwdg_init_ms(1000u);

    uint32_t last = 0;
    for (;;) {
        yjr_iwdg_feed();
        if (yjr_g_ms - last >= 1000u) {
            last = yjr_g_ms;
            GPIOC->ODR ^= (1u << 13);
            printf("rx alive %lu ms\r\n", (unsigned long)yjr_g_ms);
        }
        int c = yjr_uart_getc();
        if (c >= 0) {
            yjr_uart_putc((char)c); /* 回显，P2/Task 2 起改为命令行 */
        }
    }
}
