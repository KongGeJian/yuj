#include "timebase.h"

#include "main.h"
#include "yjr_irq.h"

static uint32_t s_last_cyc;
static uint32_t s_cyc_rem; /* 未满 1µs 的周期余数（0..71） */
static uint64_t s_us_total;

void yjr_timebase_init(void)
{
    /* ARMv7-M DWT 周期计数器：72 cycles/µs；32 位回绕周期仅 59.65s */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    s_last_cyc = 0u;
    s_cyc_rem = 0u;
    s_us_total = 0u;
}

uint32_t yjr_ms_now(void)
{
    return HAL_GetTick();
}

uint64_t yjr_us_now(void)
{
    /* CYCCNT/72 直接截断成 32 位会在 59.65s 处回绕（且不是 2^32µs 回绕，差值不可用），
     * 曾导致失步预测把正常帧间隔误判为超时并进入全信道扫频。这里累计 32 位周期差，
     * 得到单调 64 位微秒时基；主循环调用间隔远小于回绕周期。 */
    uint32_t primask = yjr_irq_save();
    uint32_t cyc = DWT->CYCCNT;
    uint32_t delta = cyc - s_last_cyc;
    s_last_cyc = cyc;
    uint32_t rem = (delta % 72u) + s_cyc_rem;
    s_us_total += (delta / 72u) + (rem / 72u);
    s_cyc_rem = rem % 72u;
    uint64_t us = s_us_total;
    yjr_irq_restore(primask);
    return us;
}
