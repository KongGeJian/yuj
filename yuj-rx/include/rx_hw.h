#pragma once

#include <stdint.h>

/* ---------- RCC ---------- */
#define RCC_BASE 0x40021000u
#define RCC_CR      (*(volatile uint32_t *)(RCC_BASE + 0x00u))
#define RCC_CFGR    (*(volatile uint32_t *)(RCC_BASE + 0x04u))
#define RCC_APB2ENR (*(volatile uint32_t *)(RCC_BASE + 0x18u))
#define RCC_APB1ENR (*(volatile uint32_t *)(RCC_BASE + 0x1Cu))

#define RCC_CR_HSEON  (1u << 16)
#define RCC_CR_HSERDY (1u << 17)
#define RCC_CR_PLLON  (1u << 24)
#define RCC_CR_PLLRDY (1u << 25)

#define RCC_APB2ENR_AFIOEN  (1u << 0)
#define RCC_APB2ENR_IOPAEN  (1u << 2)
#define RCC_APB2ENR_IOPBEN  (1u << 3)
#define RCC_APB2ENR_IOPCEN  (1u << 4)
#define RCC_APB2ENR_SPI1EN  (1u << 12)
#define RCC_APB2ENR_USART1EN (1u << 14)

#define RCC_APB1ENR_TIM2EN (1u << 0)
#define RCC_APB1ENR_TIM4EN (1u << 2)

/* ---------- FLASH ---------- */
#define FLASH_ACR (*(volatile uint32_t *)0x40022000u)

/* ---------- GPIO ---------- */
typedef struct {
    volatile uint32_t CRL, CRH, IDR, ODR, BSRR, BRR, LCKR;
} rx_gpio_t;

#define GPIOA ((rx_gpio_t *)0x40010800u)
#define GPIOB ((rx_gpio_t *)0x40010C00u)
#define GPIOC ((rx_gpio_t *)0x40011000u)

/* 输出：cnf 00 通用推挽 / 01 通用开漏 / 10 复用推挽 / 11 复用开漏
 * 输入：cnf 00 模拟 / 01 浮空 / 10 上拉或下拉（ODR 选择）
 * mode：00 输入；10 输出 2MHz；11 输出 50MHz */
static inline void rx_gpio_cfg(rx_gpio_t *g, unsigned pin, unsigned cnf, unsigned mode)
{
    volatile uint32_t *cr = (pin < 8u) ? &g->CRL : &g->CRH;
    unsigned sh = (pin & 7u) * 4u;
    *cr = (*cr & ~(0xFu << sh)) | (((cnf << 2) | mode) << sh);
}

/* ---------- USART1 ---------- */
typedef struct {
    volatile uint32_t SR, DR, BRR, CR1, CR2, CR3, GTPR;
} rx_usart_t;

#define USART1 ((rx_usart_t *)0x40013800u)

/* ---------- SPI1 ---------- */
typedef struct {
    volatile uint32_t CR1, CR2, SR, DR, CRCPR, RXCRCR, TXCRCR, I2SCFGR, I2SPR;
} rx_spi_t;

#define SPI1 ((rx_spi_t *)0x40013000u)

/* ---------- TIM2/TIM4（通用定时器，布局相同） ---------- */
typedef struct {
    volatile uint32_t CR1, CR2, SMCR, DIER, SR, EGR, CCMR1, CCMR2, CCER, CNT, PSC, ARR;
    volatile uint32_t RCR;
    volatile uint32_t CCR1, CCR2, CCR3, CCR4;
} rx_tim_t;

#define TIM2 ((rx_tim_t *)0x40000000u)
#define TIM4 ((rx_tim_t *)0x40000800u)

/* ---------- SysTick（Cortex-M3 内核） ---------- */
#define SYST_CSR   (*(volatile uint32_t *)0xE000E010u)
#define SYST_RVR   (*(volatile uint32_t *)0xE000E014u)
#define SYST_CVR   (*(volatile uint32_t *)0xE000E018u)

/* ---------- IWDG ---------- */
typedef struct {
    volatile uint32_t KR, PR, RLR, SR;
} rx_iwdg_t;

#define IWDG ((rx_iwdg_t *)0x40003000u)
