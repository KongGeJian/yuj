#include "pwm.h"

#include "main.h"
#include "tim.h"

/* TIM2 = CH1–4，TIM4 = CH5–8；时基（PSC/ARR）在 MX_TIM2/4_Init 配置 */

static uint32_t chan_of(unsigned ch)
{
    static const uint32_t map[4] = {TIM_CHANNEL_1, TIM_CHANNEL_2, TIM_CHANNEL_3, TIM_CHANNEL_4};
    return map[(ch - 1u) & 3u];
}

static TIM_HandleTypeDef *tim_of(unsigned ch)
{
    return (ch <= 4u) ? &htim2 : &htim4;
}

void yjr_pwm_init(void)
{
    /* 两路计数器背靠背启动（skew ≈ 数次指令）：同源时钟、同 PSC/ARR，无长期漂移 */
    __HAL_TIM_ENABLE(&htim2);
    __HAL_TIM_ENABLE(&htim4);
    yjr_pwm_enable(false); /* 上电默认不输出，待链路就绪后放行 */
}

void yjr_pwm_enable(bool on)
{
    for (unsigned ch = 1; ch <= 4u; ch++) {
        TIM_CCxChannelCmd(TIM2, chan_of(ch), on ? TIM_CCx_ENABLE : TIM_CCx_DISABLE);
        TIM_CCxChannelCmd(TIM4, chan_of(ch), on ? TIM_CCx_ENABLE : TIM_CCx_DISABLE);
    }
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
    /* CCR 预装载（TIM_AUTORELOAD_PRELOAD + OCPreload 默认使能）：下个周期边界生效 */
    __HAL_TIM_SET_COMPARE(tim_of(ch), chan_of(ch), us);
    return us;
}

void yjr_pwm_readback(yjr_pwm_regs_t *tim2, yjr_pwm_regs_t *tim4)
{
    const TIM_TypeDef *src[2] = {htim2.Instance, htim4.Instance};
    yjr_pwm_regs_t *dst[2] = {tim2, tim4};
    for (unsigned i = 0u; i < 2u; i++) {
        const TIM_TypeDef *t = src[i];
        yjr_pwm_regs_t *o = dst[i];
        o->psc = (uint32_t)t->PSC;
        o->arr = (uint32_t)t->ARR;
        o->ccmr1 = (uint32_t)t->CCMR1;
        o->ccmr2 = (uint32_t)t->CCMR2;
        o->ccer = (uint32_t)t->CCER;
        o->ccr[0] = (uint32_t)t->CCR1;
        o->ccr[1] = (uint32_t)t->CCR2;
        o->ccr[2] = (uint32_t)t->CCR3;
        o->ccr[3] = (uint32_t)t->CCR4;
    }
}
