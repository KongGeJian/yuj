#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 板级定义：引脚表与板级常量的唯一真源。
 *
 * 来源：docs/pcb.md §2.2（引脚预算）＋ live EDA 网表（U1 ESP32-S3-WROOM-1 全焊盘核对，
 * 2026-12-02）。改板只改这里，HAL 层不重复写引脚。
 *
 * 注意：IO35–37 被 PSRAM 占用；IO19/20 为原生 USB；直连 GPIO 已用满（见 pcb.md §2.2）。
 *
 * 命名：`BOARD_<DEV>_<PROP>` 统一设备前缀；引脚一律 `BOARD_<DEV>_PIN_<SIGNAL>`，
 * 且 PIN_* 均为 GPIO 编号（可直接赋给 gpio_num_t）。排针脚位用 `HDR_` 另行命名。
 */

/* ---- SPI2：LCD（ST7789，240×320，4-Line SPI；RST 并 EN、MISO 省） ---- */
/* host_id 是 IDF 枚举值（SPI2_HOST=1、SPI3_HOST=2），不是外设编号 */
#define BOARD_LCD_SPI_HOST 1 /* SPI2_HOST；IO12/IO11 为 SPI2 原生脚 */
#define BOARD_LCD_PIN_SCK  12
#define BOARD_LCD_PIN_MOSI 11
#define BOARD_LCD_PIN_CS   10
#define BOARD_LCD_PIN_DC   9
#define BOARD_LCD_PIN_TE   8
#define BOARD_LCD_H_RES    240
#define BOARD_LCD_V_RES    320

/* ---- SPI3：nRF24（E01 模块，专用总线，≤10MHz） ---- */
#define BOARD_NRF_SPI_HOST 2 /* SPI3_HOST（枚举值；外设编号 = host_id + 1） */
#define BOARD_NRF_PIN_SCK  3
#define BOARD_NRF_PIN_MOSI 4
#define BOARD_NRF_PIN_MISO 5
#define BOARD_NRF_PIN_CS   6
#define BOARD_NRF_PIN_CE   7
#define BOARD_NRF_PIN_IRQ  2

/* ---- I2C0：ADS7828（0x48）+ MPU6050（0x68），采样总线 ---- */
#define BOARD_I2C0_PORT    0 /* I2C_NUM_0 */
#define BOARD_I2C0_PIN_SDA 18
#define BOARD_I2C0_PIN_SCL 17
#define BOARD_ADS7828_ADDR 0x48
#define BOARD_MPU6050_ADDR 0x68

/* ---- I2C1：TCA9555 ×2，IO 总线 ---- */
#define BOARD_I2C1_PORT    1 /* I2C_NUM_1 */
#define BOARD_I2C1_PIN_SDA 16
#define BOARD_I2C1_PIN_SCL 15
/* TCA#1（0x20）按键位（原理图 P3；按下 = 0）：
 * P0_0..P0_7 = U/D/L/R/X/Y/A/B；P1_0..P1_3 = L1/L2/R1/R2；P1_4..P1_7 = EXT_IO#1 */
#define BOARD_TCA1_ADDR    0x20 /* #1：方向+XYAB（P0）+ 肩键（P1_0..3）+ 扩展（P1_4..7） */
#define BOARD_TCA2_ADDR    0x21 /* #2：拨杆（P0）、慢信号（P1） */

/* TCA9555 #2 P1 位定义（见 pcb.md §2.3.2） */
#define BOARD_TCA2_P1_BACKLIGHT    0 /* 输出，高 = 背光开 */
#define BOARD_TCA2_P1_TP5100_CHRG  1
#define BOARD_TCA2_P1_IP2326_LED   2
#define BOARD_TCA2_P1_CH224_PG     3
#define BOARD_TCA2_P1_TP5100_STDBY 4 /* 未接：P1_4 实为 EXT_IO#2 14（原理图 P3） */

/* ---- I2S：MAX98357A（DIN/BCLK/LRC；SD 硬件接电平，无 MCLK） ---- */
#define BOARD_I2S_PIN_BCLK 13
#define BOARD_I2S_PIN_LRC  14
#define BOARD_I2S_PIN_DIN  21

/* ---- 其余直连 GPIO ---- */
#define BOARD_MOTOR_PIN_PWM 40 /* AO3400A 栅极，高 = 马达开 */
#define BOARD_RGB_PIN_DIN   48 /* WS2812B DIN（R14 0Ω） */
#define BOARD_BAT_PIN_ADC   1  /* S3 ADC1_CH0，68K/15K 分压 */
#define BOARD_KEY_PIN_VIEW  41
#define BOARD_KEY_PIN_MENU  42
#define BOARD_KEY_PIN_BOOT  0 /* 兼用户键 */
#define BOARD_UART_PIN_TX   43
#define BOARD_UART_PIN_RX   44

/* ---- 电池分压（pcb.md §2.3.2） ---- */
#define BOARD_BAT_DIV_TOP_OHM 68000
#define BOARD_BAT_DIV_BOT_OHM 15000

/**
 * 板级初始化：目前只做常量自检与启动日志（引脚由各 HAL 申请）。
 * 调用时机：app_main 最早阶段，早于任何 HAL。
 */
esp_err_t yjc_board_init(void);

#ifdef __cplusplus
}
#endif
