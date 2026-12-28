#pragma once

#include <stdbool.h>
#include <stdint.h>

/** 定时器寄存器快照（CLI 回读用，字段语义见硬件参考手册）。 */
typedef struct {
    uint32_t psc;
    uint32_t arr;
    uint32_t ccmr1;
    uint32_t ccmr2;
    uint32_t ccer;
    uint32_t ccr[4];
} yjr_pwm_regs_t;

void yjr_pwm_init(void);
unsigned yjr_pwm_set(unsigned ch, unsigned us); /* 返回实际生效值，0 = 非法通道 */
void yjr_pwm_enable(bool on);                   /* CCER 0x1111/0，输出总门控 */

/** 读取 TIM2（CH1–4）/ TIM4（CH5–8）当前寄存器快照。 */
void yjr_pwm_readback(yjr_pwm_regs_t *tim2, yjr_pwm_regs_t *tim4);
