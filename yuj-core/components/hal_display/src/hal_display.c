#include "hal_display.h"

#include "board.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_lcd_io_spi.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_st7789.h"
#include "esp_log.h"

static const char *TAG = "hal_display";

#define LCD_SPI_HOST ((spi_host_device_t)BOARD_LCD_SPI_HOST)
#define LCD_PCLK_HZ  (40 * 1000 * 1000) /* 保守档；ST7789 上限与走线余量待首件实测再提 */

static esp_lcd_panel_io_handle_t s_io;
static esp_lcd_panel_handle_t s_panel;
static uint16_t s_line[BOARD_LCD_H_RES];

esp_err_t yjc_display_init(void)
{
    spi_bus_config_t bus_cfg = {
        .mosi_io_num = BOARD_LCD_PIN_MOSI,
        .miso_io_num = -1,
        .sclk_io_num = BOARD_LCD_PIN_SCK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = BOARD_LCD_H_RES * 32 * sizeof(uint16_t),
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(LCD_SPI_HOST, &bus_cfg, SPI_DMA_CH_AUTO), TAG, "spi2 bus init");

    esp_lcd_panel_io_spi_config_t io_cfg = {
        .cs_gpio_num = BOARD_LCD_PIN_CS,
        .dc_gpio_num = BOARD_LCD_PIN_DC,
        .spi_mode = 0,
        .pclk_hz = LCD_PCLK_HZ,
        .trans_queue_depth = 10,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi(LCD_SPI_HOST, &io_cfg, &s_io), TAG, "panel io");

    esp_lcd_panel_dev_config_t panel_cfg = {
        .reset_gpio_num = -1, /* RST 并 EN，面板随 S3 复位 */
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_st7789(s_io, &panel_cfg, &s_panel), TAG, "st7789 panel");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(s_panel), TAG, "panel reset");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(s_panel), TAG, "panel init");
    /* 2.4" IPS 常见需要反色；若首件颜色异常，改这里（§2.4） */
    ESP_RETURN_ON_ERROR(esp_lcd_panel_invert_color(s_panel, true), TAG, "panel invert");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(s_panel, true), TAG, "panel on");

    ESP_LOGI(TAG, "ST7789 %dx%d ready (SPI%d %dMHz, cs=%d dc=%d)", BOARD_LCD_H_RES, BOARD_LCD_V_RES,
             BOARD_LCD_SPI_HOST + 1, LCD_PCLK_HZ / 1000000, BOARD_LCD_PIN_CS, BOARD_LCD_PIN_DC);
    return ESP_OK;
}

esp_lcd_panel_handle_t display_panel(void)
{
    return s_panel;
}

esp_lcd_panel_io_handle_t display_io(void)
{
    return s_io;
}

esp_err_t display_fill(uint16_t rgb565)
{
    if (!s_panel) {
        return ESP_ERR_INVALID_STATE;
    }
    for (int i = 0; i < BOARD_LCD_H_RES; i++) {
        s_line[i] = rgb565;
    }
    for (int y = 0; y < BOARD_LCD_V_RES; y++) {
        ESP_RETURN_ON_ERROR(esp_lcd_panel_draw_bitmap(s_panel, 0, y, BOARD_LCD_H_RES, y + 1, s_line), TAG,
                            "draw row %d", y);
    }
    return ESP_OK;
}

esp_err_t display_color_bars(void)
{
    if (!s_panel) {
        return ESP_ERR_INVALID_STATE;
    }
    static const uint16_t colors[8] = {
        0xFFFF, /* white */
        0xFFE0, /* yellow */
        0x07FF, /* cyan */
        0x07E0, /* green */
        0xF81F, /* magenta */
        0xF800, /* red */
        0x001F, /* blue */
        0x0000, /* black */
    };
    const int bar_w = BOARD_LCD_H_RES / 8;
    for (int i = 0; i < BOARD_LCD_H_RES; i++) {
        s_line[i] = colors[i / bar_w < 8 ? i / bar_w : 7];
    }
    for (int y = 0; y < BOARD_LCD_V_RES; y++) {
        ESP_RETURN_ON_ERROR(esp_lcd_panel_draw_bitmap(s_panel, 0, y, BOARD_LCD_H_RES, y + 1, s_line), TAG,
                            "draw bars row %d", y);
    }
    return ESP_OK;
}
