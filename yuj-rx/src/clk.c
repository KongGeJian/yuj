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
    /* 读 CVR → 读 ms → 再读 CVR：第二次 CVR 更大说明期间发生回卷，ms 补 1；
     * 亚 ms 部分取第二次 CVR，避免 ms 与 CVR 撕裂导致时间倒流。 */
    uint32_t c1 = SYST_CVR;
    uint32_t ms = yjr_g_ms;
    uint32_t c2 = SYST_CVR;
    if (c2 > c1) {
        ms++;
    }
    return ms * 1000u + (SYST_RVR - c2) / 72u;
}
