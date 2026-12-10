#include "clk.h"

#include "rx_hw.h"

volatile uint32_t yjr_g_ms;

void yjr_clk_init_72mhz(void)
{
    RCC_CR |= RCC_CR_HSEON;
    while ((RCC_CR & RCC_CR_HSERDY) == 0u) {
    }
    FLASH_ACR = 0x12u; /* 2WS + prefetch */
    /* PLL = HSE(8MHz) × 9；APB1 = HCLK/2；APB2 = HCLK */
    RCC_CFGR = (1u << 16) | (0x7u << 18) | (0x4u << 8);
    RCC_CR |= RCC_CR_PLLON;
    while ((RCC_CR & RCC_CR_PLLRDY) == 0u) {
    }
    RCC_CFGR = (RCC_CFGR & ~0x3u) | 0x2u; /* SW = PLL */
    while (((RCC_CFGR >> 2) & 0x3u) != 0x2u) {
    }
}

void yjr_systick_init_1ms(void)
{
    SYST_RVR = 72000u - 1u; /* 72MHz / 1000 */
    SYST_CVR = 0u;
    SYST_CSR = 0x7u; /* CLKSOURCE | TICKINT | ENABLE */
}

uint32_t yjr_us_now(void)
{
    uint32_t ms = yjr_g_ms;
    uint32_t sub = (SYST_RVR - SYST_CVR) / 72u; /* 72MHz → µs */
    return ms * 1000u + sub;
}
