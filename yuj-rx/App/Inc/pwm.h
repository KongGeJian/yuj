#pragma once

#include <stdbool.h>

void yjr_pwm_init(void);
unsigned yjr_pwm_set(unsigned ch, unsigned us); /* 返回实际生效值，0 = 非法通道 */
void yjr_pwm_enable(bool on);                   /* CCER 0x1111/0，输出总门控 */
