#include "main.h"
#include "stm32f1xx_it.h"

#include "link.h"

void NMI_Handler(void)
{
}

void HardFault_Handler(void)
{
    for (;;) {
    }
}

void MemManage_Handler(void)
{
    for (;;) {
    }
}

void BusFault_Handler(void)
{
    for (;;) {
    }
}

void UsageFault_Handler(void)
{
    for (;;) {
    }
}

void SVC_Handler(void)
{
}

void DebugMon_Handler(void)
{
}

void PendSV_Handler(void)
{
}

void SysTick_Handler(void)
{
    HAL_IncTick();
    yjr_link_tick_1ms(); /* 只置 failsafe 标志，不碰 SPI/串口 */
}
