#include "timebase.h"

#include "main.h"

void yjr_timebase_init(void)
{
    /* Cortex-M3 DWT：24 位 CYCCNT 的 M3 实现实际按 32 位回绕（ARMv7-M 定义） */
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
