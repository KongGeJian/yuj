#include "app_ui.h"

#include "esp_check.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "hal_display.h"
#include "hal_io.h"
#include "lvgl.h"

static const char *TAG = "app_ui";

static lv_display_t *s_disp;

esp_err_t yjc_ui_init(void)
{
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
        .rotation = {
            .swap_xy = false,
            .mirror_x = false,
            .mirror_y = false,
        },
        .flags = {
            .buff_dma = false,
            .buff_spiram = true,
            .sw_rotate = false,
        },
    };
    s_disp = lvgl_port_add_disp(&disp_cfg);
    if (s_disp == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    if (lvgl_port_lock(0)) {
        lv_obj_t *scr = lv_scr_act();
        lv_obj_set_style_bg_color(scr, lv_color_hex(0x0F172A), 0);
        lv_obj_t *label = lv_label_create(scr);
        lv_label_set_text(label, "YJ CORE");
        lv_obj_set_style_text_color(label, lv_color_hex(0xF8FAFC), 0);
        lv_obj_center(label);
        lvgl_port_unlock();
    }

    (void)io_backlight_set(true);
    ESP_LOGI(TAG, "LVGL %d.%d ready", LVGL_VERSION_MAJOR, LVGL_VERSION_MINOR);
    return ESP_OK;
}
