#pragma once

#include <stdint.h>

#include "main.h"

/** 短临界区：保存并屏蔽可屏蔽中断，返回原 PRIMASK 供恢复。 */

static inline uint32_t yjr_irq_save(void)
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    return primask;
}

static inline void yjr_irq_restore(uint32_t primask)
{
    __set_PRIMASK(primask);
}
