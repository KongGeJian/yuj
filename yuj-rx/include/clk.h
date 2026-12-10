#pragma once

#include <stdint.h>

extern volatile uint32_t g_ms;

void clk_init_72mhz(void);
void systick_init_1ms(void);
