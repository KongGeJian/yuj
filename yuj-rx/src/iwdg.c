#include "iwdg.h"

#include "rx_hw.h"

void yjr_iwdg_init_ms(uint32_t ms)
{
    IWDG->KR = 0x5555u; /* 解除保护 */
    IWDG->PR = 0x4u;    /* LSI(40kHz)/64 = 625Hz */
    uint32_t reload = (625u * ms) / 1000u;
    if (reload > 0xFFFu) {
        reload = 0xFFFu;
    }
    IWDG->RLR = reload;
    IWDG->KR = 0xCCCCu; /* 启动后不可停 */
}

void yjr_iwdg_feed(void)
{
    IWDG->KR = 0xAAAAu;
}
