#pragma once

void yjr_pwm_init(void);
unsigned yjr_pwm_set(unsigned ch, unsigned us); /* 返回实际生效值，0 = 非法通道 */
