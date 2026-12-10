#include "iwdg.h"

#include "rx_hw.h"

void yjr_iwdg_init_ms(uint32_t ms)
{
    IWDG->KR = 0x5555u; /* 解除保护 */
    while (IWDG->SR & (1u << 0)) { /* PVU */
    }
    IWDG->PR = 0x4u;    /* LSI(40kHz)/64 = 625Hz */
    while (IWDG->SR & (1u << 0)) { /* PVU */
    }
    uint32_t reload = (625u * ms) / 1000u;
    if (reload > 0xFFFu) {
        reload = 0xFFFu;
    }
    IWDG->RLR = reload;
    while (IWDG->SR & (1u << 1)) { /* RVU */
    }
    while (IWDG->SR & ((1u << 0) | (1u << 1))) { /* PVU|RVU 均完成 */
    }
    IWDG->KR = 0xCCCCu; /* 启动后不可停 */
}

void yjr_iwdg_feed(void)
{
    IWDG->KR = 0xAAAAu;
}
