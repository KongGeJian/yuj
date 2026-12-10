#pragma once

#include <stdint.h>

extern volatile uint32_t yjr_g_ms;

void yjr_clk_init_72mhz(void);
void yjr_systick_init_1ms(void);
uint32_t yjr_us_now(void);
