#include "timebase.h"

#include "main.h"

void yjr_timebase_init(void)
{
    /* ARMv7-M DWT 周期计数器：32 位自由运行（72 cycles/µs），回绕按差值比较处理 */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

uint32_t yjr_ms_now(void)
{
    return HAL_GetTick();
}

uint32_t yjr_us_now(void)
{
    return DWT->CYCCNT / 72u; /* HCLK 72MHz */
}
