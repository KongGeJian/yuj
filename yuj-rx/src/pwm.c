#include "pwm.h"

#include "rx_hw.h"

static void tim_pwm_init(rx_tim_t *t)
{
    t->PSC = 71u;    /* 72MHz/72 = 1MHz */
    t->ARR = 19999u; /* 1MHz/20000 = 50Hz */
    t->CCMR1 = 0x6868u; /* CH1/CH2 PWM1 + 预装载 */
    t->CCMR2 = 0x6868u; /* CH3/CH4 PWM1 + 预装载 */
    t->CCER = 0x1111u;  /* CC1E..CC4E 高有效 */
    t->CR1 = (1u << 7); /* ARPE；CEN 待两路对齐后统一启动 */
    t->CCR1 = 1500u;
    t->CCR2 = 1500u;
    t->CCR3 = 1500u;
    t->CCR4 = 1500u;
}

void yjr_pwm_init(void)
{
    RCC_APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_IOPBEN;
    RCC_APB1ENR |= RCC_APB1ENR_TIM2EN | RCC_APB1ENR_TIM4EN;
    for (unsigned p = 0; p <= 3u; p++) {
        rx_gpio_cfg(GPIOA, p, 0x2u, 0x2u); /* PA0-PA3 复用推挽 2MHz（50Hz 信号够用） */
    }
    for (unsigned p = 6; p <= 9u; p++) {
        rx_gpio_cfg(GPIOB, p, 0x2u, 0x2u); /* PB6-PB9 复用推挽 2MHz */
    }
    tim_pwm_init(TIM2);
    tim_pwm_init(TIM4);
    /* 近同时启动（skew < 1 µs）：同源时钟、同 PSC/ARR，无漂移 */
    TIM2->EGR = 1u;
    TIM4->EGR = 1u;
    TIM2->CR1 |= 1u;
    TIM4->CR1 |= 1u;
    yjr_pwm_enable(false); /* 上电默认不输出，待链路就绪后放行 */
}

void yjr_pwm_enable(bool on)
{
    uint32_t v = on ? 0x1111u : 0u;
    TIM2->CCER = v;
    TIM4->CCER = v;
}

unsigned yjr_pwm_set(unsigned ch, unsigned us)
{
    if (ch < 1u || ch > 8u) {
        return 0u;
    }
    if (us < 1000u) {
        us = 1000u;
    }
    if (us > 2000u) {
        us = 2000u;
    }
    rx_tim_t *t = (ch <= 4u) ? TIM2 : TIM4;
    volatile uint32_t *ccr = &t->CCR1 + ((ch - 1u) & 3u);
    *ccr = us; /* OCxPE 预装载：下个周期边界生效，不重置计数器 */
    return us;
}
