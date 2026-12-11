#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f1xx_hal.h"

void Error_Handler(void);

/* 板级引脚（CubeMX 标签）：改接线时同步修改这里与 MX_GPIO_Init */
#define LED_Pin            GPIO_PIN_13 /* 低有效 */
#define LED_GPIO_Port      GPIOC
#define KEY_Pin            GPIO_PIN_11 /* 绑定键，按下接地 */
#define KEY_GPIO_Port      GPIOB
#define NRF_CSN_Pin        GPIO_PIN_4
#define NRF_CSN_GPIO_Port  GPIOA
#define NRF_CE_Pin         GPIO_PIN_0
#define NRF_CE_GPIO_Port   GPIOB
#define NRF_IRQ_Pin        GPIO_PIN_1 /* 当前轮询，保留引脚定义 */
#define NRF_IRQ_GPIO_Port  GPIOB

extern SPI_HandleTypeDef hspi1;
extern TIM_HandleTypeDef htim2;
extern TIM_HandleTypeDef htim4;
extern UART_HandleTypeDef huart1;
extern IWDG_HandleTypeDef hiwdg;

#ifdef __cplusplus
}
#endif
