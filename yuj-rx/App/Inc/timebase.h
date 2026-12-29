#pragma once

#include <stdint.h>

/** 时基：ms 来自 HAL SysTick（HAL_GetTick，32 位毫秒）；µs 为 DWT 周期计数器扩展的单调 64 位微秒时基。 */

void yjr_timebase_init(void);
uint32_t yjr_ms_now(void);
uint64_t yjr_us_now(void);
