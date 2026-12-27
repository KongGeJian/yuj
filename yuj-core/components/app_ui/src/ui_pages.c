#include "ui_pages.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "lvgl.h"
#include "svc_input.h"
#include "svc_model.h"
#include "svc_power.h"
#include "ui_components.h"
#include "ui_theme.h"
#include "yjc_events.h"
#include "svc_feedback.h"
#include "svc_led.h"
#include "svc_link.h"
#include "svc_diag.h"
#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "svc_storage.h"
#include "yuj_version.h"
#include "hal_io.h"
#include "esp_timer.h"
#include "assets/icons_gen.h"
#include "yuj_build_stamp.h"
#include "ui_internal.h"

const char *k_menu_titles[MENU_PAGES] = {"模型管理", "游戏大厅", "模拟手柄", "网络信息", "系统设置"};
ui_mode_t s_mode = MODE_MAIN_A;
ui_mode_t s_main_mode = MODE_MAIN_A; /* 最近一次停留的 A/B 主界面，供菜单 View 直达 */
uint8_t s_menu_page;
uint8_t s_level2_page;
bool s_newbie;
bool s_muted;
bool s_beep;
bool s_backlight = true;
bool s_debug_page; /* DEBUG 主页面开关（默认关） */
bool s_led_on = true;
uint8_t s_led_bri = YJC_LED_BRI_MID;
uint16_t s_bl_timeout_s; /* 0=关 */
int64_t s_last_activity_us;
bool s_bl_sleeping;   /* 背光超时息屏；任意键先唤醒不触发动作 */
bool s_bl_lit = true; /* 缓存当前背光 GPIO 状态，避免每键重复 I2C 写 */
char s_log[FAULT_LOG_CAP][48];
uint8_t s_log_n;
static ui_statusbar_t s_sb;
lv_obj_t *s_page_area;
lv_obj_t *s_level2;
lv_obj_t *s_menu;
ui_indicators_t s_ind;

#define UI_REPEAT_INTERVAL_MS 100u
#define UI_REPEAT_STEP10_MS   1400u /* LONG(600ms) 起再 1.4s：长按满 2s 后步长 ×10 */
static lv_timer_t *s_repeat_timer;
static uint8_t s_repeat_key;
static bool s_repeat_active;
static uint16_t s_repeat_ms;
static uint8_t s_nav_step = 1u;
/* 仅内容变化才 set_text：避免 10Hz 刷新时无谓 invalidate/布局重算（浪费 core0 CPU） */
/* 二级页 NavBar：高 24 深色条 + 1px 分割线，左侧面包屑（相对一级页路径，根为 "/"） */
/* 旋钮指针：0..100 对应 135°..405°（底左起顺时针 270°），中心 (21,21)、半径 17.5 */
void menu_build(lv_obj_t *parent)
{
    s_menu = lv_obj_create(parent);
    lv_obj_remove_style_all(s_menu);
    lv_obj_set_size(s_menu, 240, 300);
    lv_obj_set_style_bg_color(s_menu, ui_color(UI_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(s_menu, LV_OPA_COVER, 0);

    for (int i = 0; i < MENU_PAGES; i++) {
        /* 图标序号 = 一级页序号（docs/icons/0.主菜单，脚本按序号生成符号） */
        lv_obj_t *tile = lv_image_create(s_menu);
        lv_image_set_src(tile, ui_icon_menu((uint8_t)i));
        lv_obj_set_pos(tile, 72, 34);
        lv_obj_set_hidden(tile, true);
        lv_obj_set_user_data(tile, (void *)(intptr_t)(i + 1));
        lv_obj_t *lbl = lv_label_create(s_menu);
        lv_label_set_text(lbl, k_menu_titles[i]);
        lv_obj_set_style_text_font(lbl, UI_FONT_TITLE, 0);
        lv_obj_set_style_text_color(lbl, ui_color(UI_COLOR_TEXT), 0);
        lv_obj_set_pos(lbl, 120 - (int)strlen(k_menu_titles[i]) * 3, 140);
        lv_obj_set_hidden(lbl, true);
        lv_obj_set_user_data(lbl, (void *)(intptr_t)(i + 1));
    }
    ui_indicators_create(&s_ind, s_menu, MENU_PAGES);
    /* 线框 §16：指示器水平居中，位于内容区下方（页面区 y=240）；创建后 layout 前 get_width 不可靠，直接算总宽 */
    const int ind_w = 20 + (MENU_PAGES - 1) * (15 + 13);
    lv_obj_set_pos(s_ind.box, (240 - ind_w) / 2, 240);
}

void menu_show_page(uint8_t page)
{
    s_menu_page = page;
    uint32_t child_cnt = lv_obj_get_child_count(s_menu);
    for (uint32_t i = 0; i < child_cnt; i++) {
        lv_obj_t *c = lv_obj_get_child(s_menu, i);
        intptr_t idx = (intptr_t)lv_obj_get_user_data(c);
        if (idx > 0) {
            if ((uint8_t)idx - 1u == page) {
                lv_obj_set_hidden(c, false);
            } else {
                lv_obj_set_hidden(c, true);
            }
        }
    }
    ui_indicators_update(&s_ind, page);
}

static const ui_page_ops_t *level2_ops(uint8_t page)
{
    if (page == 0u) {
        return &model_page_ops;
    }
    if (page == 4u) {
        return &settings_page_ops;
    }
    return &stub_page_ops;
}

static void level2_build(uint8_t page)
{
    s_level2_page = page;
    const ui_page_ops_t *ops = level2_ops(page);
    if (ops->enter != NULL) {
        ops->enter();
    } else {
        page_stub_build(s_page_area, page);
    }
}

uint8_t ui_nav_step(void)
{
    return s_nav_step;
}

static void repeat_stop(void)
{
    s_repeat_active = false;
    s_nav_step = 1u;
    if (s_repeat_timer != NULL) {
        lv_timer_pause(s_repeat_timer);
    }
}

static void repeat_apply(void)
{
    if (s_mode != MODE_LEVEL2) {
        repeat_stop();
        return;
    }
    const ui_page_ops_t *ops = level2_ops(s_level2_page);
    if (ops->on_key != NULL && ops->on_key(s_repeat_key)) {
        if (ops->hint != NULL) {
            ui_hint_show(ops->hint());
        }
    }
}

static void repeat_timer_cb(lv_timer_t *t)
{
    (void)t;
    if (!s_repeat_active) {
        return;
    }
    if (s_repeat_ms < UI_REPEAT_STEP10_MS) {
        s_repeat_ms += UI_REPEAT_INTERVAL_MS;
    }
    s_nav_step = (s_repeat_ms >= UI_REPEAT_STEP10_MS) ? 10u : 1u;
    repeat_apply();
}

static void repeat_start(uint8_t key_id)
{
    s_repeat_active = true;
    s_repeat_key = key_id;
    s_repeat_ms = 0;
    s_nav_step = 1u;
    if (s_repeat_timer != NULL) {
        lv_timer_resume(s_repeat_timer);
    }
    repeat_apply();
}

void log_clear(void)
{
    s_log_n = 0u;
}

void log_add(const char *what)
{
    uint32_t sec = (uint32_t)(esp_timer_get_time() / 1000000);
    uint8_t slot = (uint8_t)(s_log_n % FAULT_LOG_CAP);
    lv_snprintf(s_log[slot], sizeof(s_log[slot]), "%02u:%02u %s", (unsigned)((sec / 60u) % 100u), (unsigned)(sec % 60u),
                what);
    s_log_n++;
}

uint8_t fault_log_count(void)
{
    return s_log_n;
}

const char *fault_log_at(uint8_t idx)
{
    return s_log[idx % FAULT_LOG_CAP];
}

void cfg_set_u8(const char *key, uint8_t v)
{
    nvs_handle_t h;
    if (nvs_open(YJC_NVS_CFG, NVS_READWRITE, &h) == ESP_OK) {
        (void)nvs_set_u8(h, key, v);
        (void)nvs_commit(h);
        nvs_close(h);
    }
}

uint8_t cfg_get_u8(const char *key, uint8_t def)
{
    nvs_handle_t h;
    uint8_t v = def;
    if (nvs_open(YJC_NVS_CFG, NVS_READONLY, &h) == ESP_OK) {
        (void)nvs_get_u8(h, key, &v);
        nvs_close(h);
    }
    return v;
}
static void show_mode(ui_mode_t m)
{
    s_mode = m;
    if (m == MODE_MAIN_A || m == MODE_MAIN_B || m == MODE_DEBUG) {
        s_main_mode = m;
    }
    page_main_set_mode(m);
    debug_page_set_visible(m == MODE_DEBUG);
    lv_obj_set_hidden(s_menu, m != MODE_MENU);
    if (s_level2 != NULL) {
        lv_obj_set_hidden(s_level2, m != MODE_LEVEL2);
    }
    if (m == MODE_DEBUG) {
        debug_page_refresh();
    }
    /* 切换页面整屏重绘（含状态栏/提示条），不留上一页残留 */
    lv_obj_invalidate(lv_screen_active());
}

static void on_log_event(void *arg, esp_event_base_t base, int32_t event_id, void *data)
{
    (void)arg;
    (void)data;
    /* 只记录不可自恢复的故障与关键操作；链路断开/重连、绑定超时、低电告警不记。 */
    if (base == YJC_EVENT_LINK && event_id == YJC_BIND_OK) {
        log_add("操作: 绑定成功");
    } else if (base == YJC_EVENT_INPUT && event_id == YJC_INPUT_FAULT) {
        log_add("故障: 输入故障");
    }
}

void ui_pages_init(void)
{
    s_newbie = cfg_get_u8("newbie", 0u) != 0u;
    s_muted = cfg_get_u8("mute", 0u) != 0u;
    s_beep = cfg_get_u8("beep", 1u) != 0u;
    s_bl_timeout_s = cfg_get_u8("blto", 0u);
    s_debug_page = cfg_get_u8("dbgpage", 0u) != 0u;
    s_led_on = cfg_get_u8(YJC_NVS_KEY_LED_ON, 1u) != 0u;
    s_led_bri = cfg_get_u8(YJC_NVS_KEY_LED_BRI, YJC_LED_BRI_MID);
    if (s_led_bri >= YJC_LED_BRI_COUNT) {
        s_led_bri = YJC_LED_BRI_MID;
    }
    yjc_led_set_enabled(s_led_on);
    yjc_led_set_brightness((yjc_led_brightness_t)s_led_bri);
    s_last_activity_us = esp_timer_get_time();
    debug_page_log_init();
    ui_hint_set_persistent(s_newbie);
    yjc_feedback_set_mute(s_muted);
    yjc_feedback_set_key_beep(s_beep);
    (void)esp_event_handler_register(YJC_EVENT_LINK, ESP_EVENT_ANY_ID, on_log_event, NULL);
    (void)esp_event_handler_register(YJC_EVENT_INPUT, ESP_EVENT_ANY_ID, on_log_event, NULL);
    lv_obj_t *scr = lv_scr_act();
    lv_obj_set_style_bg_color(scr, ui_color(UI_COLOR_BG), 0);

    ui_statusbar_create(&s_sb, scr);

    s_page_area = lv_obj_create(scr);
    lv_obj_remove_style_all(s_page_area);
    lv_obj_set_size(s_page_area, 240, 300);
    lv_obj_set_pos(s_page_area, 0, UI_STATUS_H);

    page_main_build(s_page_area);
    debug_page_build(s_page_area);
    menu_build(s_page_area);

    ui_hint_create(scr);
    if (s_repeat_timer == NULL) {
        s_repeat_timer = lv_timer_create(repeat_timer_cb, UI_REPEAT_INTERVAL_MS, NULL);
        if (s_repeat_timer != NULL) {
            lv_timer_pause(s_repeat_timer);
        }
    }
    show_mode(MODE_MAIN_A);
    menu_show_page(0);
    ui_hint_show(UI_HINT_MAIN_A);
}

static ui_batt_state_t batt_state(const yjc_power_snapshot_t *pw)
{
    if (pw->charge == YJC_CHARGE_FAULT) {
        return UI_BATT_FAULT;
    }
    if (pw->charge == YJC_CHARGE_FAST) {
        return UI_BATT_FAST;
    }
    if (pw->charge == YJC_CHARGE_SLOW) {
        return UI_BATT_SLOW;
    }
    if (pw->charge == YJC_CHARGE_FULL || pw->level >= 100) {
        return UI_BATT_FULL;
    }
    if (pw->level < 20) {
        return UI_BATT_LOW;
    }
    return UI_BATT_NORMAL;
}

static void backlight_activity(void)
{
    s_last_activity_us = esp_timer_get_time();
    if (s_backlight && !s_bl_lit) {
        (void)io_backlight_set(true);
        s_bl_lit = true;
    }
}

void ui_pages_tick(void)
{
    if (s_bl_timeout_s > 0u && !s_bl_sleeping) {
        int64_t idle_us = esp_timer_get_time() - s_last_activity_us;
        if (idle_us > (int64_t)s_bl_timeout_s * 1000000) {
            (void)io_backlight_set(false);
            s_bl_lit = false;
            s_bl_sleeping = true;
        }
    }
    if (s_mode == MODE_LEVEL2) {
        const ui_page_ops_t *ops = level2_ops(s_level2_page);
        if (ops->on_tick != NULL) {
            ops->on_tick();
        }
    }
    yjc_power_snapshot_t pw;
    yjc_input_snapshot_t in;
    bool pw_ok = yjc_power_snapshot(&pw);
    bool in_ok = yjc_input_snapshot(&in);

    const char *center = "A";
    if (s_mode == MODE_MAIN_B) {
        center = "B";
    } else if (s_mode == MODE_DEBUG) {
        center = "DEBUG";
        debug_page_refresh();
    } else if (s_mode == MODE_MENU) {
        static char pbuf[8];
        lv_snprintf(pbuf, sizeof(pbuf), "%u/%u", s_menu_page + 1, MENU_PAGES);
        center = pbuf;
    } else if (s_mode == MODE_LEVEL2) {
        center = k_menu_titles[s_level2_page];
    }

    yjc_link_status_t lk;
    (void)yjc_link_status(&lk);
    int lq_dn = lk.lq_down;
    int lq_up = lk.lq_up;
    uint8_t pct = pw_ok ? pw.level : 0;
    ui_batt_state_t bs = pw_ok ? batt_state(&pw) : UI_BATT_NORMAL;
    ui_statusbar_update(&s_sb, lq_dn, lq_up, center, pct, bs);

    if (!in_ok) {
        return;
    }

    if (s_mode == MODE_MAIN_A || s_mode == MODE_MAIN_B) {
        page_main_refresh(s_mode, &in, &pw, &lk);
    }
}

static void leave_level2_cleanup(void)
{
    const ui_page_ops_t *ops = level2_ops(s_level2_page);
    if (ops->leave != NULL) {
        ops->leave();
    }
}

/* 回到最近停留的 A/B 主界面 */
static void go_main(void)
{
    if (s_mode == MODE_LEVEL2) {
        leave_level2_cleanup();
    }
    ui_mode_t target = s_main_mode;
    if (target == MODE_DEBUG && !s_debug_page) {
        target = MODE_MAIN_A;
    }
    show_mode(target);
    ui_hint_show(target == MODE_MAIN_A ? UI_HINT_MAIN_A : UI_HINT_MAIN);
}

/* 任意页按 Menu 直达一级菜单；从二级进入时停在对应一级页 */
static void go_menu_root(void)
{
    if (s_mode == MODE_LEVEL2) {
        leave_level2_cleanup();
        s_menu_page = s_level2_page;
    }
    menu_show_page(s_menu_page);
    show_mode(MODE_MENU);
    ui_hint_show("←→ 切页  A 进入  View 主页");
}

void ui_pages_key(uint8_t key_id, int event_id)
{
    /* 息屏后首键只唤醒背光，不触发页面动作；长按/抬键事件一并忽略。 */
    if (s_bl_sleeping) {
        if (event_id != YJC_KEY_DOWN) {
            return;
        }
        s_bl_sleeping = false;
        backlight_activity();
        return;
    }
    if (event_id == YJC_KEY_UP && s_repeat_active && s_repeat_key == key_id) {
        repeat_stop();
    }
    if (event_id == YJC_KEY_DOWN) {
        backlight_activity();
    }
    /* 模态页（按键矩阵测试 / 关于页滚屏）优先消费事件 */
    if (s_mode == MODE_LEVEL2) {
        const ui_page_ops_t *ops = level2_ops(s_level2_page);
        if (ops->modal_key != NULL && ops->modal_key(key_id, event_id)) {
            repeat_stop();
            if (ops->hint != NULL) {
                ui_hint_show(ops->hint());
            }
            return;
        }
    }
    if (event_id == YJC_KEY_LONG) {
        /* 方向键长按加速（仅二级页）：LONG 立即推进一步，之后 100ms/次；满 2s 步长 ×10 */
        if (s_mode == MODE_LEVEL2 && (key_id == YJC_KEY_UP_ID || key_id == YJC_KEY_DOWN_ID ||
                                      key_id == YJC_KEY_LEFT_ID || key_id == YJC_KEY_RIGHT_ID)) {
            repeat_start(key_id);
        }
        return;
    }
    if (event_id != YJC_KEY_DOWN) {
        return;
    }
    repeat_stop();
    backlight_activity();
    switch (key_id) {
    case YJC_KEY_UP_ID:
    case YJC_KEY_DOWN_ID:
    case YJC_KEY_LEFT_ID:
    case YJC_KEY_RIGHT_ID:
        (void)yjc_feedback_play(YJC_FB_MENU_MOVE);
        break;
    case YJC_KEY_A_ID:
    case YJC_KEY_MENU_ID:
        (void)yjc_feedback_play(YJC_FB_CONFIRM);
        break;
    case YJC_KEY_VIEW_ID:
    case YJC_KEY_B_ID:
        (void)yjc_feedback_play(YJC_FB_BACK);
        break;
    case YJC_KEY_X_ID:
    case YJC_KEY_Y_ID:
        (void)yjc_feedback_play(YJC_FB_KEY);
        break;
    default:
        break; /* 肩键等特殊场景（开火/撞击）不走按键音/震动 */
    }
    /* 全局导航：Menu 任意页进一级菜单；View 在菜单内直达 A/B 主界面 */
    if (key_id == YJC_KEY_MENU_ID) {
        if (s_mode == MODE_MAIN_A || s_mode == MODE_MAIN_B || s_mode == MODE_DEBUG || s_mode == MODE_LEVEL2) {
            go_menu_root();
        }
        return;
    }
    if (key_id == YJC_KEY_VIEW_ID && (s_mode == MODE_MENU || s_mode == MODE_LEVEL2)) {
        go_main();
        return;
    }
    switch (s_mode) {
    case MODE_MAIN_A:
        if (key_id == YJC_KEY_A_ID) {
            /* A 页手动绑定：未在进行中则发起（最多 YJC_LINK_BIND_ROUNDS 轮，rx 需按住 PB11） */
            yjc_link_status_t lks;
            if (yjc_link_status(&lks) == ESP_OK && lks.bind != YJC_LINK_BIND_RUNNING) {
                if (yjc_link_bind_start() == ESP_OK) {
                    log_add("操作: 发起绑定");
                }
            }
            ui_hint_show(UI_HINT_MAIN_A);
        } else if (key_id == YJC_KEY_VIEW_ID) {
            show_mode(MODE_MAIN_B);
            ui_hint_show(UI_HINT_MAIN);
        }
        break;
    case MODE_MAIN_B:
        if (key_id == YJC_KEY_VIEW_ID) {
            show_mode(s_debug_page ? MODE_DEBUG : MODE_MAIN_A);
            ui_hint_show((!s_debug_page) ? UI_HINT_MAIN_A : UI_HINT_MAIN);
        }
        break;
    case MODE_DEBUG:
        if (key_id == YJC_KEY_VIEW_ID) {
            show_mode(MODE_MAIN_A);
            ui_hint_show(UI_HINT_MAIN_A);
        } else if (key_id == YJC_KEY_UP_ID || key_id == YJC_KEY_DOWN_ID) {
            debug_page_scroll(key_id == YJC_KEY_UP_ID ? -22 : 22);
        }
        break;
    case MODE_MENU:
        if (key_id == YJC_KEY_LEFT_ID) {
            menu_show_page((s_menu_page + MENU_PAGES - 1) % MENU_PAGES);
        } else if (key_id == YJC_KEY_RIGHT_ID) {
            menu_show_page((s_menu_page + 1) % MENU_PAGES);
        } else if (key_id == YJC_KEY_A_ID) {
            level2_build(s_menu_page);
            show_mode(MODE_LEVEL2);
            ui_hint_show("↑↓ 选择  A 进入  B 返回");
        }
        break;
    case MODE_LEVEL2: {
        const ui_page_ops_t *ops = level2_ops(s_level2_page);
        if (ops->on_key != NULL && ops->on_key(key_id)) {
            ui_hint_show(ops->hint != NULL ? ops->hint() : "");
            break;
        }
        if (key_id == YJC_KEY_B_ID) {
            go_menu_root(); /* 二级主视图 B = 返回一级菜单 */
        }
        break;
    }
    default:
        break;
    }
}
