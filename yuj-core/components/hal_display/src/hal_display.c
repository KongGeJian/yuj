#include "hal_display.h"

#include "board.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_lcd_io_spi.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_st7789.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "hal_display";

#define LCD_SPI_HOST ((spi_host_device_t)BOARD_LCD_SPI_HOST)
#define LCD_PCLK_HZ  (40 * 1000 * 1000) /* 保守档；ST7789 上限与走线余量待首件实测再提 */

#define LCD_FILL_ROWS     16   /* display_fill 每次 16 行，减少命令轮询次数 */
#define LCD_CMD_VCOMS     0xBB /* ST7789 VCOMS：0.025V/LSB，0.1V 起 */
#define LCD_VCOMS_TUNED   0x1B /* 0.775V：实测 0x1A~0x1C(0.75~0.8V) 无残影，取窗口中间值；默认 0x20(0.9V) 残影明显 */
#define LCD_CMD_TEON      0x35 /* Tearing Effect Line On：参数 0x00 = V-blanking only */
#define LCD_TE_TIMEOUT_MS 40
#define LCD_TE_MAX_FAIL   3
static esp_lcd_panel_io_handle_t s_io;
static esp_lcd_panel_handle_t s_panel;
static SemaphoreHandle_t s_te_sem;
static uint8_t s_te_fail;
static bool s_te_sync_on;

static void IRAM_ATTR te_isr(void *arg)
{
    (void)arg;
    BaseType_t woken = pdFALSE;
    if (s_te_sem != NULL) {
        xSemaphoreGiveFromISR(s_te_sem, &woken);
    }
    if (woken == pdTRUE) {
        portYIELD_FROM_ISR();
    }
}

/* 配置 ST7789 TE 输出并接 GPIO8 下降沿中断（每帧一次，作为帧边界） */
static void te_sync_init(void)
{
    uint8_t te_mode = 0x00; /* Mode 1：TE 仅在 V-blanking 输出 */
    if (esp_lcd_panel_io_tx_param(s_io, LCD_CMD_TEON, &te_mode, 1) != ESP_OK) {
        ESP_LOGW(TAG, "TEON failed, TE sync disabled");
        return;
    }
    s_te_sem = xSemaphoreCreateBinary();
    if (s_te_sem == NULL) {
        ESP_LOGW(TAG, "TE sem alloc failed");
        return;
    }
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << BOARD_LCD_PIN_TE,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
        .intr_type = GPIO_INTR_NEGEDGE,
    };
    if (gpio_config(&cfg) != ESP_OK) {
        ESP_LOGW(TAG, "TE gpio config failed");
        return;
    }
    esp_err_t isr_err = gpio_install_isr_service(0);
    if (isr_err != ESP_OK && isr_err != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(TAG, "GPIO ISR service failed: %s", esp_err_to_name(isr_err));
        return;
    }
    if (gpio_isr_handler_add((gpio_num_t)BOARD_LCD_PIN_TE, te_isr, NULL) != ESP_OK) {
        ESP_LOGW(TAG, "TE ISR add failed");
        return;
    }
    s_te_sync_on = true;
    ESP_LOGI(TAG, "TE sync enabled on GPIO%d (V-blanking, falling edge)", BOARD_LCD_PIN_TE);
}
static uint16_t s_line[BOARD_LCD_H_RES];
static uint16_t s_fill[BOARD_LCD_H_RES * LCD_FILL_ROWS];

esp_err_t yjc_display_init(void)
{
    spi_bus_config_t bus_cfg = {
        .mosi_io_num = BOARD_LCD_PIN_MOSI,
        .miso_io_num = -1,
        .sclk_io_num = BOARD_LCD_PIN_SCK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        /* ≥ LVGL 单次 flush 块（app_ui：240×40 RGB565 = 19200B），避免大块被拆成两笔事务 */
        .max_transfer_sz = BOARD_LCD_H_RES * 40 * sizeof(uint16_t),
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
    /* VCOM 调校：面板残影主因是直流残留，0x20 默认值偏高 */
    uint8_t vcoms = LCD_VCOMS_TUNED;
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_tx_param(s_io, LCD_CMD_VCOMS, &vcoms, 1), TAG, "panel vcom");
    /* 2.4" IPS 常见需要反色；若首件颜色异常，改这里（§2.4） */
    ESP_RETURN_ON_ERROR(esp_lcd_panel_invert_color(s_panel, true), TAG, "panel invert");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(s_panel, true), TAG, "panel on");
    te_sync_init();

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

esp_err_t display_draw_bitmap(int x_start, int y_start, int x_end, int y_end, const void *color_data)
{
    if (!s_panel) {
        return ESP_ERR_INVALID_STATE;
    }
    return esp_lcd_panel_draw_bitmap(s_panel, x_start, y_start, x_end, y_end, color_data);
}

void display_te_wait(void)
{
    if (!s_te_sync_on || s_te_sem == NULL) {
        return;
    }
    /* 丢弃上一帧残留的边沿，等到下一帧边界再开始刷 GRAM */
    (void)xSemaphoreTake(s_te_sem, 0);
    if (xSemaphoreTake(s_te_sem, pdMS_TO_TICKS(LCD_TE_TIMEOUT_MS)) != pdTRUE) {
        if (++s_te_fail >= LCD_TE_MAX_FAIL) {
            s_te_sync_on = false;
            ESP_LOGW(TAG, "TE timeout x%u, TE sync disabled", (unsigned)s_te_fail);
        }
    } else {
        s_te_fail = 0;
    }
}

esp_err_t display_fill(uint16_t rgb565)
{
    if (!s_panel) {
        return ESP_ERR_INVALID_STATE;
    }
    for (int i = 0; i < BOARD_LCD_H_RES * LCD_FILL_ROWS; i++) {
        s_fill[i] = rgb565;
    }
    for (int y = 0; y < BOARD_LCD_V_RES; y += LCD_FILL_ROWS) {
        int y_end = y + LCD_FILL_ROWS;
        if (y_end > BOARD_LCD_V_RES) {
            y_end = BOARD_LCD_V_RES;
        }
        ESP_RETURN_ON_ERROR(esp_lcd_panel_draw_bitmap(s_panel, 0, y, BOARD_LCD_H_RES, y_end, s_fill), TAG,
                            "fill rows %d-%d", y, y_end);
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
