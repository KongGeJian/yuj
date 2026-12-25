#include "app_ui.h"

#include "esp_check.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "hal_display.h"
#include "hal_io.h"
#include "lvgl.h"
#include "svc_input.h"
#include "ui_pages.h"
#include "yjc_events.h"

static const char *TAG = "app_ui";

static lv_display_t *s_disp;

static void ui_tick_timer_cb(lv_timer_t *t)
{
    (void)t;
    ui_pages_tick();
}

static void on_input_event(void *arg, esp_event_base_t base, int32_t event_id, void *data)
{
    (void)arg;
    (void)base;
    const yjc_key_event_t *ev = (const yjc_key_event_t *)data;
    if (ev == NULL) {
        return;
    }
    if (lvgl_port_lock(10)) {
        ui_pages_key(ev->key_id, (int)event_id);
        lvgl_port_unlock();
    }
}

esp_err_t yjc_ui_init(void)
{
    /* LVGL 端口要求 panel 句柄非 NULL（add_disp 内断言），生产路径需先初始化显示 HAL */
    if (display_panel() == NULL) {
        ESP_RETURN_ON_ERROR(yjc_display_init(), TAG, "display init");
    }

    lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    port_cfg.task_priority = 5;
    port_cfg.task_stack = 6144;
    port_cfg.task_affinity = 0;
    port_cfg.timer_period_ms = 5;
    ESP_RETURN_ON_ERROR(lvgl_port_init(&port_cfg), TAG, "lvgl port init");

    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle = NULL,
        .panel_handle = display_panel(),
        .buffer_size = 240 * 40,
        .double_buffer = true,
        .hres = 240,
        .vres = 320,
        .monochrome = false,
        .color_format = LV_COLOR_FORMAT_RGB565,
        .rotation = {
            .swap_xy = false,
            .mirror_x = false,
            .mirror_y = false,
        },
        .flags = {
            .buff_dma = false,
            .buff_spiram = true,
            .sw_rotate = false,
            /* ST7789 默认 RAMCTL 大端接收，LVGL RGB565 缓冲为小端，需交换字节 */
            .swap_bytes = true,
        },
    };
    s_disp = lvgl_port_add_disp(&disp_cfg);
    if (s_disp == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    if (!lvgl_port_lock(0)) {
        return ESP_ERR_TIMEOUT;
    }
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x0F172A), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_t *label = lv_label_create(scr);
    lv_label_set_text(label, "YJ CORE");
    lv_obj_set_style_text_color(label, lv_color_white(), 0);
    lv_obj_center(label);
    esp_err_t backlight_err = io_backlight_set(true);
    lvgl_port_unlock();
    if (backlight_err != ESP_OK) {
        ESP_LOGW(TAG, "backlight on failed: %s", esp_err_to_name(backlight_err));
    }

    ESP_LOGI(TAG, "LVGL %d.%d ready", LVGL_VERSION_MAJOR, LVGL_VERSION_MINOR);
    return ESP_OK;
}
