#pragma once

#include <stdint.h>

/** 时基：ms 来自 HAL SysTick（HAL_GetTick），µs 来自 DWT 周期计数器（72 cycles/µs）。
 *  均为 32 位自由运行计数，只允许做差值比较（无符号回绕安全）。 */

void yjr_timebase_init(void);
uint32_t yjr_ms_now(void);
uint32_t yjr_us_now(void);
