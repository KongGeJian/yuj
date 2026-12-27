#include "app_ui.h"

#include "assets/icons_gen.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "hal_display.h"
#include "hal_io.h"
#include "lvgl.h"
#include "svc_input.h"
#include "ui_pages.h"
#include "yjc_events.h"
#include "yuj_build_stamp.h"

static const char *TAG = "app_ui";

typedef struct {
    uint8_t key_id;
    int event_id;
} ui_key_msg_t;

static QueueHandle_t s_key_queue;
static TaskHandle_t s_key_task;
static void ui_input_task(void *arg);

const char *yjc_ui_build_stamp(void)
{
    return YJC_BUILD_STAMP;
}

#define UI_SPLASH_MIN_MS      2000 /* logo 最短展示时长（从 splash 上屏算起） */
#define UI_TICK_MS            100  /* 页面快照绑定刷新 10Hz */
#define UI_BACKLIGHT_DELAY_MS 100  /* 等首帧 splash 刷到屏上再开背光，避免露出 GRAM 旧画面 */

static lv_display_t *s_disp;
static lv_obj_t *s_splash;

bool yjc_ui_splash_done(void)
{
    return s_splash == NULL;
}

static lv_timer_t *s_tick_timer;
static int64_t s_splash_t0_us;
static bool s_te_wait_next = true;

/* LVGL flush：每帧首次刷屏前等待 TE 帧边界；RGB565 字节交换后异步写 GRAM */
static void display_flush_cb(lv_display_t *drv, const lv_area_t *area, uint8_t *px_map)
{
    uint32_t px = lv_area_get_size(area);
    uint16_t *p = (uint16_t *)px_map;
    for (uint32_t i = 0; i < px; i++) {
        p[i] = (uint16_t)((p[i] >> 8) | (p[i] << 8));
    }
    if (s_te_wait_next) {
        display_te_wait();
        s_te_wait_next = false;
    }
    (void)display_draw_bitmap(area->x1, area->y1, area->x2 + 1, area->y2 + 1, px_map);
    if (lv_display_flush_is_last(drv)) {
        s_te_wait_next = true;
    }
}

static void on_input_event(void *arg, esp_event_base_t base, int32_t event_id, void *data);

static void ui_tick_timer_cb(lv_timer_t *t)
{
    (void)t;
    ui_pages_tick();
}

/* 到最短展示时长后移除 splash，露出已建好的页面 */
static void splash_remove_cb(lv_timer_t *t)
{
    lv_timer_delete(t);
    if (s_splash != NULL) {
        lv_obj_delete(s_splash);
        s_splash = NULL;
    }
    ESP_LOGI(TAG, "splash done: logo shown %lld ms (t=%lld ms)",
             (long long)((esp_timer_get_time() - s_splash_t0_us) / 1000), (long long)(esp_timer_get_time() / 1000));
}

/* 首帧渲染完成后再开背光：开机期间屏保持黑，不显示复位前 GRAM 残留 */
static void backlight_on_cb(lv_timer_t *t)
{
    lv_timer_delete(t);
    esp_err_t err = io_backlight_set(true);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "backlight on failed: %s", esp_err_to_name(err));
    }
}

/* 全屏 splash 容器（不透明底 + 居中 logo），盖在页面上方 */
static void splash_create(lv_obj_t *scr)
{
    s_splash = lv_obj_create(scr);
    lv_obj_remove_style_all(s_splash);
    lv_obj_set_size(s_splash, LV_PCT(100), LV_PCT(100));
    lv_obj_set_pos(s_splash, 0, 0);
    /* 纯黑底（类 mac 开机只有一个 logo） */
    lv_obj_set_style_bg_color(s_splash, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(s_splash, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(s_splash, false);
    lv_obj_set_clickable(s_splash, false);
    lv_obj_t *logo = lv_image_create(s_splash);
    lv_image_set_src(logo, &ic_logo);
    lv_obj_center(logo);
    s_splash_t0_us = esp_timer_get_time();
}

esp_err_t yjc_ui_init(void)
{
    /* LVGL 端口要求 panel + panel IO 句柄非 NULL（add_disp 内断言），生产路径需先初始化显示 HAL */
    if (display_panel() == NULL || display_io() == NULL) {
        ESP_RETURN_ON_ERROR(yjc_display_init(), TAG, "display init");
    }

    /* 上电/复位后 GRAM 可能残留上一次画面：背光尚关时整屏清黑 */
    esp_err_t fill_err = display_fill(0x0000);
    if (fill_err != ESP_OK) {
        ESP_LOGW(TAG, "panel clear failed: %s", esp_err_to_name(fill_err));
    }

    lvgl_port_cfg_t port_cfg = ESP_LVGL_PORT_INIT_CONFIG();
    port_cfg.task_priority = 5;
    port_cfg.task_stack = 6144;
    port_cfg.task_affinity = 0;
    port_cfg.timer_period_ms = 5;
    ESP_RETURN_ON_ERROR(lvgl_port_init(&port_cfg), TAG, "lvgl port init");

    const lvgl_port_display_cfg_t disp_cfg = {
        .io_handle = display_io(),
        .panel_handle = display_panel(),
        .buffer_size = 240 * 40,
        .double_buffer = true,
        .hres = 240,
        .vres = 320,
        .monochrome = false,
        .color_format = LV_COLOR_FORMAT_RGB565,
        .rotation =
            {
                .swap_xy = false,
                /* 屏为倒置装配（绕法线旋转 180°），X/Y 同时镜像校正 */
                .mirror_x = true,
                .mirror_y = true,
            },
        .flags =
            {
                .buff_dma = true, /* 内部 DMA RAM 双缓冲：免 PSRAM→临时缓冲拷贝，链路更短 */
                .buff_spiram = false,
                .sw_rotate = false,
                /* ST7789 默认 RAMCTL 大端接收，LVGL RGB565 缓冲为小端，需交换字节 */
                .swap_bytes = true,
            },
    };
    /* 持锁建显示 + splash：避免 LVGL 任务在两者之间先渲染默认主题浅色底（开机白闪） */
    if (!lvgl_port_lock(portMAX_DELAY)) {
        return ESP_ERR_TIMEOUT;
    }
    s_disp = lvgl_port_add_disp(&disp_cfg);
    if (s_disp == NULL) {
        lvgl_port_unlock();
        return ESP_ERR_INVALID_STATE;
    }
    /* 接管 flush：port 的 flush_ready 回调仍由 panel IO 完成中断触发，这里只做 TE 帧同步与写 GRAM */
    lv_display_set_flush_cb(s_disp, display_flush_cb);
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    splash_create(scr);
    lv_timer_create(backlight_on_cb, UI_BACKLIGHT_DELAY_MS, NULL);
    lvgl_port_unlock();

    ESP_LOGI(TAG, "LVGL %d.%d ready, splash at %lld ms", LVGL_VERSION_MAJOR, LVGL_VERSION_MINOR,
             (long long)(esp_timer_get_time() / 1000));
    return ESP_OK;
}

esp_err_t yjc_ui_pages_start(void)
{
    if (s_disp == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!lvgl_port_lock(portMAX_DELAY)) {
        return ESP_ERR_TIMEOUT;
    }
    /* 服务就绪后建页面体系；splash 继续盖在上面保证 logo 展示时长 */
    ui_pages_init();
    if (s_key_queue == NULL) {
        s_key_queue = xQueueCreate(16, sizeof(ui_key_msg_t));
    }
    if (s_key_queue != NULL && s_key_task == NULL) {
        if (xTaskCreatePinnedToCore(ui_input_task, "ui_input", 6144, NULL, 6, &s_key_task, 0) != pdPASS) {
            ESP_LOGE(TAG, "ui input task create failed");
        }
    }
    (void)esp_event_handler_register(YJC_EVENT_INPUT, ESP_EVENT_ANY_ID, on_input_event, NULL);
    if (s_splash != NULL) {
        lv_obj_move_foreground(s_splash);
    }
    if (s_tick_timer == NULL) {
        s_tick_timer = lv_timer_create(ui_tick_timer_cb, UI_TICK_MS, NULL);
    }
    int64_t elapsed_ms = (esp_timer_get_time() - s_splash_t0_us) / 1000;
    int32_t remain_ms = (int32_t)(UI_SPLASH_MIN_MS - elapsed_ms);
    if (remain_ms > 0) {
        lv_timer_create(splash_remove_cb, (uint32_t)remain_ms, NULL);
    } else if (s_splash != NULL) {
        lv_obj_delete(s_splash);
        s_splash = NULL;
        ESP_LOGI(TAG, "pages ready after %lld ms, splash removed", (long long)elapsed_ms);
    }
    lvgl_port_unlock();
    ESP_LOGI(TAG, "UI pages built at %lld ms (splash min %d ms)", (long long)elapsed_ms, UI_SPLASH_MIN_MS);
    return ESP_OK;
}

/* 事件循环任务栈很小（默认 2304B），只投递按键消息；页面构建在独立 UI 输入任务中执行 */
static void on_input_event(void *arg, esp_event_base_t base, int32_t event_id, void *data)
{
    (void)arg;
    (void)base;
    const yjc_key_event_t *ev = (const yjc_key_event_t *)data;
    if (ev == NULL || s_key_queue == NULL) {
        return;
    }
    ui_key_msg_t msg = {.key_id = ev->key_id, .event_id = (int)event_id};
    (void)xQueueSend(s_key_queue, &msg, 0);
}

static void ui_input_task(void *arg)
{
    (void)arg;
    ui_key_msg_t msg;
    for (;;) {
        if (xQueueReceive(s_key_queue, &msg, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (lvgl_port_lock(1000)) {
            ui_pages_key(msg.key_id, msg.event_id);
            lvgl_port_unlock();
        }
    }
}
