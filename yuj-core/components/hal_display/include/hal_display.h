#pragma once

#include <stdint.h>

#include "esp_err.h"
#include "esp_lcd_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 显示 HAL（ST7789 / 240×320 / 4-Line SPI，走 esp_lcd）。
 * 换屏只改 HAL 内部命令表与配置，上层不感知（铁律③）。
 * 背光不在本组件：TCA9555 #2 P1_0，由 hal_io 控制（见 pcb.md §2.3.2）。
 */

esp_err_t yjc_display_init(void);

/** 返回 ST7789 panel 句柄（LVGL 端口用）；init 之前为 NULL。 */
esp_lcd_panel_handle_t display_panel(void);

/** 返回 ST7789 panel IO 句柄（esp_lvgl_port 2.9+ 要求 disp_cfg.io_handle 非 NULL）；init 之前为 NULL。 */
esp_lcd_panel_io_handle_t display_io(void);

/** 整屏填充 RGB565 颜色。 */
esp_err_t display_fill(uint16_t rgb565);

/** 自检用：8 色竖条。 */
esp_err_t display_color_bars(void);

#ifdef __cplusplus
}
#endif
