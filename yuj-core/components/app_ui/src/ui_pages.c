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

typedef enum { MODE_MAIN_A = 0, MODE_MAIN_B, MODE_DEBUG, MODE_MENU, MODE_LEVEL2 } ui_mode_t;

#define MENU_PAGES 5
static const char *k_menu_titles[MENU_PAGES] = {"模型管理", "游戏大厅", "模拟手柄", "网络信息", "系统设置"};
/* 拨杆物理布局 2-3-3-2（左→右）：LEV1/LEV4 为 2 档，LEV2/LEV3 为 3 档 */
static const bool k_lev_2pos[4] = {true, false, false, true};

static ui_mode_t s_mode = MODE_MAIN_A;
static ui_mode_t s_main_mode = MODE_MAIN_A; /* 最近一次停留的 A/B 主界面，供菜单 View 直达 */
static uint8_t s_menu_page;
static uint8_t s_level2_page;
static uint8_t s_model_view; /* 0 主 / 1 列表 / 2 模板 / 3 设置 */
static uint8_t s_model_sel;
static uint8_t s_model_back_sel; /* 返回模型管理主视图时恢复的焦点行 */
static uint8_t s_ms_tab;         /* 模型设置页签：0 通道 / 1 失控 / 2 输出 */
static uint8_t s_ms_ch;          /* 模型设置当前通道 0..11 */
static bool s_ms_edit;           /* 模型设置编辑态 */
static lv_obj_t *s_l2_rows[8];
static uint8_t s_l2_row_count;

static void settings_page_build(void);
static bool settings_page_key(uint8_t key_id);
static void settings_page_tick(void);
static void model_page_build(void);
static void log_add(const char *what);

/* 系统设置页 */
static uint8_t s_set_view; /* 0 主 / 1 校准 / 2 绑定 / 3 显示 / 4 信息 / 5 关于 / 6 复位确认 / 7 故障日志 */
static uint8_t s_set_sel;
static uint8_t s_set_back_sel; /* 返回系统设置主视图时恢复的焦点行 */
static lv_obj_t *s_set_rows[8];
static uint8_t s_set_count;
static uint8_t s_cal_step;
static uint8_t s_cal_axis;
static bool s_newbie;
static bool s_muted;
static bool s_beep;
static bool s_backlight = true;
static bool s_debug_page; /* DEBUG 主页面开关（默认关） */
static bool s_led_on = true;
static uint8_t s_led_bri = YJC_LED_BRI_MID;
static uint32_t s_refresh_s;
static uint16_t s_bl_timeout_s; /* 0=关 */
static int64_t s_last_activity_us;
#define FAULT_LOG_CAP 16
static char s_log[FAULT_LOG_CAP][48];
static uint8_t s_log_n;

static ui_statusbar_t s_sb;
static lv_obj_t *s_page_area;
static lv_obj_t *s_main_a;
static lv_obj_t *s_main_b;
static lv_obj_t *s_menu;
static lv_obj_t *s_level2;
static ui_indicators_t s_ind;
static lv_obj_t *s_debug;
static lv_obj_t *s_debug_scroll;
static lv_obj_t *s_debug_label;

/* DEBUG 主页日志环形缓冲：最多保留 2 屏（按 Montserrat 10 行高 11px、可见 25 行计 50 行） */
#define DBG_LOG_ENTRIES    32
#define DBG_LOG_LINE_CHARS 112
#define DBG_VISIBLE_LINES  25
#define DBG_LOG_MAX_LINES  (DBG_VISIBLE_LINES * 2)
#define DBG_LOG_COLS       42 /* 224px 宽 Montserrat 10 约 42 字符/行（换行估算） */
static portMUX_TYPE s_dbg_mux = portMUX_INITIALIZER_UNLOCKED;
static char s_dbg_log[DBG_LOG_ENTRIES][DBG_LOG_LINE_CHARS];
static uint8_t s_dbg_log_head;
static uint8_t s_dbg_log_count;
static uint16_t s_dbg_log_lines;
static bool s_dbg_dirty = true;
static vprintf_like_t s_orig_log_vprintf;
static char s_dbg_text[DBG_LOG_ENTRIES * (DBG_LOG_LINE_CHARS + 1)];

static uint16_t dbg_wrapped_lines(const char *s)
{
    size_t len = strlen(s);
    if (len == 0) {
        return 0;
    }
    return (uint16_t)((len + DBG_LOG_COLS - 1u) / DBG_LOG_COLS);
}

static void debug_log_push(const char *line)
{
    size_t len = strcspn(line, "\r\n");
    if (len == 0) {
        return;
    }
    if (len >= DBG_LOG_LINE_CHARS) {
        len = DBG_LOG_LINE_CHARS - 1u;
    }
    char tmp[DBG_LOG_LINE_CHARS];
    memcpy(tmp, line, len);
    tmp[len] = '\0';
    uint16_t wrapped = dbg_wrapped_lines(tmp);

    portENTER_CRITICAL(&s_dbg_mux);
    while (s_dbg_log_count > 0u && s_dbg_log_lines + wrapped > DBG_LOG_MAX_LINES) {
        uint8_t oldest = (uint8_t)((s_dbg_log_head + DBG_LOG_ENTRIES - s_dbg_log_count) % DBG_LOG_ENTRIES);
        uint16_t ol = dbg_wrapped_lines(s_dbg_log[oldest]);
        s_dbg_log_lines = (s_dbg_log_lines > ol) ? (uint16_t)(s_dbg_log_lines - ol) : 0;
        s_dbg_log_count--;
    }
    if (s_dbg_log_count == DBG_LOG_ENTRIES) {
        uint8_t oldest = (uint8_t)((s_dbg_log_head + DBG_LOG_ENTRIES - s_dbg_log_count) % DBG_LOG_ENTRIES);
        uint16_t ol = dbg_wrapped_lines(s_dbg_log[oldest]);
        s_dbg_log_lines = (s_dbg_log_lines > ol) ? (uint16_t)(s_dbg_log_lines - ol) : 0;
        s_dbg_log_count--;
    }
    uint8_t slot = s_dbg_log_head;
    memcpy(s_dbg_log[slot], tmp, len + 1u);
    s_dbg_log_head = (uint8_t)((s_dbg_log_head + 1u) % DBG_LOG_ENTRIES);
    s_dbg_log_count++;
    s_dbg_log_lines = (uint16_t)(s_dbg_log_lines + wrapped);
    s_dbg_dirty = true;
    portEXIT_CRITICAL(&s_dbg_mux);
}

static int debug_log_vprintf(const char *fmt, va_list args)
{
    char buf[160];
    va_list copy;
    va_copy(copy, args);
    int n = vsnprintf(buf, sizeof(buf), fmt, copy);
    va_end(copy);
    if (n > 0) {
        debug_log_push(buf);
    }
    return s_orig_log_vprintf != NULL ? s_orig_log_vprintf(fmt, args) : vprintf(fmt, args);
}

static void debug_page_build(lv_obj_t *parent)
{
    s_debug = lv_obj_create(parent);
    lv_obj_remove_style_all(s_debug);
    lv_obj_set_size(s_debug, 240, 300);
    lv_obj_set_pos(s_debug, 0, 0);
    lv_obj_set_style_bg_color(s_debug, ui_color(UI_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(s_debug, LV_OPA_COVER, 0);

    s_debug_scroll = lv_obj_create(s_debug);
    lv_obj_remove_style_all(s_debug_scroll);
    lv_obj_set_size(s_debug_scroll, 224, 276);
    lv_obj_set_pos(s_debug_scroll, 6, 4);
    lv_obj_set_style_bg_color(s_debug_scroll, ui_color(UI_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(s_debug_scroll, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(s_debug_scroll, 0, 0);
    lv_obj_set_scroll_dir(s_debug_scroll, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_debug_scroll, LV_SCROLLBAR_MODE_OFF);

    s_debug_label = lv_label_create(s_debug_scroll);
    lv_label_set_long_mode(s_debug_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(s_debug_label, 224);
    lv_obj_set_style_text_font(s_debug_label, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(s_debug_label, ui_color(UI_COLOR_TEXT2), 0);
    lv_label_set_text(s_debug_label, "");
}

static void debug_page_refresh(void)
{
    if (!s_dbg_dirty || s_debug_label == NULL) {
        return;
    }
    portENTER_CRITICAL(&s_dbg_mux);
    size_t pos = 0;
    uint8_t count = s_dbg_log_count;
    uint8_t oldest = (uint8_t)((s_dbg_log_head + DBG_LOG_ENTRIES - count) % DBG_LOG_ENTRIES);
    for (uint8_t i = 0; i < count; i++) {
        const char *ln = s_dbg_log[(oldest + i) % DBG_LOG_ENTRIES];
        size_t len = strlen(ln);
        if (pos + len + 2u >= sizeof(s_dbg_text)) {
            break;
        }
        memcpy(&s_dbg_text[pos], ln, len);
        pos += len;
        s_dbg_text[pos++] = '\n';
    }
    s_dbg_text[pos] = '\0';
    s_dbg_dirty = false;
    portEXIT_CRITICAL(&s_dbg_mux);

    lv_label_set_text(s_debug_label, s_dbg_text);
    lv_obj_update_layout(s_debug_scroll);
    lv_obj_scroll_to_y(s_debug_scroll, 100000, LV_ANIM_OFF);
}

/* A 页控件 */
static lv_obj_t *s_lev_thumb[4];
static lv_obj_t *s_knob_arc[2];
static lv_obj_t *s_knob_needle[2];
static lv_point_precise_t s_knob_pts[2][2];
static lv_obj_t *s_stick_dot[2];
static lv_obj_t *s_model_lbl;
static lv_obj_t *s_link_lbl;
static lv_obj_t *s_model_img;

/* B 页控件 */
static lv_obj_t *s_lq_arc[2];
static lv_obj_t *s_lq_lbl[2];
static lv_obj_t *s_v_lbl;
static lv_obj_t *s_ch_bar[12];
static lv_obj_t *s_ch_lbl[12];

static lv_obj_t *plain(lv_obj_t *parent, uint32_t color, uint32_t radius)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_style_bg_color(o, ui_color(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_scrollable(o, false);
    return o;
}

static lv_obj_t *text(lv_obj_t *parent, const char *s, uint32_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, s);
    lv_obj_set_style_text_color(l, ui_color(color), 0);
    lv_obj_set_style_text_font(l, UI_FONT_BODY, 0);
    return l;
}

/* 仅内容变化才 set_text：避免 10Hz 刷新时无谓 invalidate/布局重算（浪费 core0 CPU） */
static void text_update(lv_obj_t *l, const char *s)
{
    const char *cur = lv_label_get_text(l);
    if (cur == NULL || strcmp(cur, s) != 0) {
        lv_label_set_text(l, s);
    }
}

/* 二级页 NavBar：高 24 深色条 + 1px 分割线，左侧面包屑（相对一级页路径，根为 "/"） */
static void navbar(lv_obj_t *parent, const char *path)
{
    lv_obj_t *bar = plain(parent, UI_COLOR_BG, 0);
    lv_obj_set_size(bar, 240, UI_NAVBAR_H);
    lv_obj_set_pos(bar, 0, 0);
    lv_obj_t *l = text(bar, path, UI_COLOR_TEXT);
    lv_obj_set_style_text_font(l, UI_FONT_NAV, 0);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 4, 0);
    lv_obj_t *div = plain(bar, UI_COLOR_CARD, 0);
    lv_obj_set_size(div, 240, 1);
    lv_obj_set_pos(div, 0, UI_NAVBAR_H - 1);
}

/* 旋钮指针：0..100 对应 135°..405°（底左起顺时针 270°），中心 (21,21)、半径 17.5 */
static void knob_set(int i, int v)
{
    lv_arc_set_value(s_knob_arc[i], v);
    const float rad = (135.0f + (float)v * 2.7f) * (float)M_PI / 180.0f;
    s_knob_pts[i][0].x = 21;
    s_knob_pts[i][0].y = 21;
    s_knob_pts[i][1].x = 21 + (int32_t)lroundf(17.5f * cosf(rad));
    s_knob_pts[i][1].y = 21 + (int32_t)lroundf(17.5f * sinf(rad));
    lv_line_set_points(s_knob_needle[i], s_knob_pts[i], 2);
}

static void main_a_build(lv_obj_t *parent)
{
    s_main_a = lv_obj_create(parent);
    lv_obj_remove_style_all(s_main_a);
    lv_obj_set_size(s_main_a, 240, 300);
    lv_obj_set_pos(s_main_a, 0, 0);
    lv_obj_set_style_bg_color(s_main_a, ui_color(UI_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(s_main_a, LV_OPA_COVER, 0);

    /* 拨杆 4 列（2-3-3-2）：20×44 圆角矩形轨道 + 分档横杠 + 14×8 滑块（线框 A 页） */
    static const int lev_x[4] = {24, 68, 148, 192};
    for (int i = 0; i < 4; i++) {
        lv_obj_t *track = plain(s_main_a, UI_COLOR_BORDER, 4);
        lv_obj_set_size(track, 20, 44);
        lv_obj_set_pos(track, lev_x[i], 10);
        if (k_lev_2pos[i]) {
            /* 2 档：中间 1 条横杠 */
            lv_obj_t *tick = plain(track, UI_COLOR_TEXT2, 0);
            lv_obj_set_size(tick, 12, 1);
            lv_obj_set_pos(tick, 4, 22);
        } else {
            /* 3 档：2 条横杠分出三段 */
            for (int t = 0; t < 2; t++) {
                lv_obj_t *tick = plain(track, UI_COLOR_TEXT2, 0);
                lv_obj_set_size(tick, 12, 1);
                lv_obj_set_pos(tick, 4, 14 + t * 16);
            }
        }
        s_lev_thumb[i] = plain(track, UI_COLOR_ACCENT, 2);
        lv_obj_set_size(s_lev_thumb[i], 14, 8);
        lv_obj_set_pos(s_lev_thumb[i], 3, 3);
    }

    /* 旋钮：42×42 圆环 + 蓝色弧 + 白色指针 + 中心点（无线框数字标签） */
    for (int i = 0; i < 2; i++) {
        const int kx = i == 0 ? 18 : 180;
        const int ky = 72;
        lv_obj_t *ring = plain(s_main_a, UI_COLOR_BG, 21);
        lv_obj_set_size(ring, 42, 42);
        lv_obj_set_pos(ring, kx, ky);
        lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(ring, 2, 0);
        lv_obj_set_style_border_color(ring, ui_color(UI_COLOR_RING), 0);

        s_knob_arc[i] = lv_arc_create(s_main_a);
        lv_obj_set_size(s_knob_arc[i], 42, 42);
        lv_obj_set_pos(s_knob_arc[i], kx, ky);
        lv_arc_set_range(s_knob_arc[i], 0, 100);
        lv_arc_set_bg_angles(s_knob_arc[i], 135, 405);
        lv_obj_set_style_arc_opa(s_knob_arc[i], LV_OPA_TRANSP, LV_PART_MAIN);
        lv_obj_set_style_arc_width(s_knob_arc[i], 2, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(s_knob_arc[i], ui_color(UI_COLOR_ACCENT), LV_PART_INDICATOR);
        lv_obj_set_style_opa(s_knob_arc[i], LV_OPA_TRANSP, LV_PART_KNOB);

        s_knob_needle[i] = lv_line_create(s_main_a);
        lv_obj_set_size(s_knob_needle[i], 42, 42);
        lv_obj_set_pos(s_knob_needle[i], kx, ky);
        lv_obj_set_style_line_width(s_knob_needle[i], 2, 0);
        lv_obj_set_style_line_color(s_knob_needle[i], ui_color(UI_COLOR_TEXT), 0);

        lv_obj_t *dot = plain(s_main_a, UI_COLOR_TEXT, 2);
        lv_obj_set_size(dot, 4, 4);
        lv_obj_set_pos(dot, kx + 19, ky + 19);
        knob_set(i, 0);
    }

    /* 模型头像（模板图标 64，按当前模型模板取） */
    s_model_img = lv_image_create(s_main_a);
    lv_image_set_src(s_model_img, ui_icon_tpl(yjc_model_current()->tpl, true));
    lv_obj_set_pos(s_model_img, 88, 55);
    lv_obj_set_style_bg_opa(s_model_img, LV_OPA_TRANSP, 0);

    /* 模型与链路摘要：定宽整行居中，随文本长度自适应居中 */
    s_model_lbl = text(s_main_a, "轮式车 车01", UI_COLOR_TEXT);
    lv_obj_set_width(s_model_lbl, 240);
    lv_obj_set_style_text_align(s_model_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(s_model_lbl, 0, 119);
    s_link_lbl = text(s_main_a, "在线 --", UI_COLOR_GREEN);
    lv_obj_set_width(s_link_lbl, 240);
    lv_obj_set_style_text_align(s_link_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(s_link_lbl, 0, 135);

    /* 摇杆：80×80 方形框 + 中心十字 + 8×8 蓝点（线框 A 页） */
    for (int i = 0; i < 2; i++) {
        const int bx = i == 0 ? 24 : 135;
        const int by = 183;
        lv_obj_t *box = plain(s_main_a, UI_COLOR_BG, 0);
        lv_obj_set_size(box, 80, 80);
        lv_obj_set_pos(box, bx, by);
        lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(box, 2, 0);
        lv_obj_set_style_border_color(box, ui_color(UI_COLOR_RING), 0);

        lv_obj_t *ch = plain(s_main_a, UI_COLOR_RING, 0);
        lv_obj_set_size(ch, 20, 1);
        lv_obj_set_pos(ch, bx + 30, by + 39);
        lv_obj_t *cv = plain(s_main_a, UI_COLOR_RING, 0);
        lv_obj_set_size(cv, 1, 20);
        lv_obj_set_pos(cv, bx + 39, by + 30);

        s_stick_dot[i] = plain(s_main_a, UI_COLOR_ACCENT, 50);
        lv_obj_set_size(s_stick_dot[i], 8, 8);
        lv_obj_set_pos(s_stick_dot[i], bx + 36, by + 36);
    }
}

static void main_b_build(lv_obj_t *parent)
{
    s_main_b = lv_obj_create(parent);
    lv_obj_remove_style_all(s_main_b);
    lv_obj_set_size(s_main_b, 240, 300);
    lv_obj_set_pos(s_main_b, 0, 0);
    lv_obj_set_style_bg_color(s_main_b, ui_color(UI_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(s_main_b, LV_OPA_COVER, 0);

    /* LQ 双环：70×70 灰环 + 绿色进度弧 + 环内百分比/下行·上行（线框 B 页） */
    static const char *lq_sub[2] = {"下行", "上行"};
    for (int i = 0; i < 2; i++) {
        const int rx = 38 + i * 94;
        lv_obj_t *ring = plain(s_main_b, UI_COLOR_BG, 35);
        lv_obj_set_size(ring, 70, 70);
        lv_obj_set_pos(ring, rx, 19);
        lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(ring, 5, 0);
        lv_obj_set_style_border_color(ring, ui_color(UI_COLOR_RING), 0);

        s_lq_arc[i] = lv_arc_create(s_main_b);
        lv_obj_set_size(s_lq_arc[i], 62, 62);
        lv_obj_set_pos(s_lq_arc[i], rx + 4, 23);
        lv_arc_set_range(s_lq_arc[i], 0, 100);
        lv_arc_set_bg_angles(s_lq_arc[i], 135, 405);
        lv_obj_set_style_arc_opa(s_lq_arc[i], LV_OPA_TRANSP, LV_PART_MAIN);
        lv_obj_set_style_arc_width(s_lq_arc[i], 4, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(s_lq_arc[i], ui_color(UI_COLOR_GREEN), LV_PART_INDICATOR);
        lv_obj_set_style_opa(s_lq_arc[i], LV_OPA_TRANSP, LV_PART_KNOB);

        s_lq_lbl[i] = text(s_main_b, "0%", UI_COLOR_TEXT);
        lv_obj_set_style_text_font(s_lq_lbl[i], UI_FONT_TITLE, 0);
        lv_obj_set_width(s_lq_lbl[i], 74);
        lv_obj_set_style_text_align(s_lq_lbl[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(s_lq_lbl[i], rx - 2, 34);

        lv_obj_t *sub = text(s_main_b, lq_sub[i], UI_COLOR_TEXT2);
        lv_obj_set_width(sub, 74);
        lv_obj_set_style_text_align(sub, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(sub, rx - 2, 55);
    }
    s_v_lbl = text(s_main_b, "TX --  RX --", UI_COLOR_TEXT);
    lv_obj_set_pos(s_v_lbl, 12, 92);

    /* 通道条：按模板通道数动态展示（两列布局，编号 1..N） */
    for (int i = 0; i < 12; i++) {
        char num[4];
        lv_snprintf(num, sizeof(num), "%d", i + 1);
        s_ch_lbl[i] = text(s_main_b, num, UI_COLOR_TEXT2);

        lv_obj_t *bar = lv_bar_create(s_main_b);
        lv_obj_set_size(bar, 80, 6);
        lv_bar_set_range(bar, 1000, 2000);
        lv_bar_set_value(bar, 1500, LV_ANIM_OFF);
        lv_obj_set_style_bg_color(bar, ui_color(UI_COLOR_BORDER), LV_PART_MAIN);
        lv_obj_set_style_bg_color(bar, ui_color(UI_COLOR_ACCENT), LV_PART_INDICATOR);
        s_ch_bar[i] = bar;
    }
}

/* 按通道数重排 B 页通道块：前 ceil(n/2) 在左列，其余在右列；未用通道隐藏 */
static void main_b_layout_channels(uint8_t n)
{
    if (n < 1u) {
        n = 1u;
    }
    if (n > YJC_MODEL_CHANNELS) {
        n = (uint8_t)YJC_MODEL_CHANNELS;
    }
    const uint8_t left = (uint8_t)((n + 1u) / 2u);
    for (uint8_t i = 0; i < YJC_MODEL_CHANNELS; i++) {
        if (i < n) {
            const uint8_t col = (i < left) ? 0u : 1u;
            const uint8_t row = (i < left) ? i : (uint8_t)(i - left);
            const int by = 124 + row * 19;
            lv_obj_set_pos(s_ch_lbl[i], col * 114 + 12, by - 5);
            lv_obj_set_pos(s_ch_bar[i], col * 114 + 28, by);
            lv_obj_remove_flag(s_ch_lbl[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_remove_flag(s_ch_bar[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_ch_lbl[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(s_ch_bar[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static void menu_build(lv_obj_t *parent)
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

static void menu_show_page(uint8_t page)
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

static const char *source_name(uint8_t src)
{
    static const char *k_src[12] = {"摇杆 L-X", "摇杆 L-Y", "摇杆 R-X", "摇杆 R-Y", "旋钮 L",   "旋钮 R",
                                    "拨杆1",    "拨杆2",    "拨杆3",    "拨杆4",    "固定中位", "固定中位"};
    return src < 12u ? k_src[src] : k_src[10];
}

static uint8_t model_settings_row_count(void)
{
    if (s_ms_tab == 0u) {
        return 7u;
    }
    return 2u;
}

static void model_settings_build(lv_obj_t *parent)
{
    const yjc_model_t *m = yjc_model_current();
    static const char *tabs[3] = {"通道", "失控", "输出"};
    for (uint8_t i = 0; i < 3u; i++) {
        lv_obj_t *t = text(parent, tabs[i], i == s_ms_tab ? UI_COLOR_ACCENT : UI_COLOR_TEXT2);
        lv_obj_set_width(t, 60);
        lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(t, 10 + i * 64, 27);
    }
    lv_obj_t *ul = plain(parent, UI_COLOR_ACCENT, 1);
    lv_obj_set_size(ul, 28, 2);
    lv_obj_set_pos(ul, 26 + s_ms_tab * 64, 44);

    char labels[8][40];
    char values[8][24];
    uint8_t n = 0;
    memset(values, 0, sizeof(values));
    const uint8_t ch = s_ms_ch;
    if (s_ms_tab == 0u) {
        lv_snprintf(labels[n], 40, "通道");
        lv_snprintf(values[n++], 24, "CH%u/12", (unsigned)(ch + 1u));
        lv_snprintf(labels[n], 40, "源");
        lv_snprintf(values[n++], 24, "%s", source_name(m->source[ch]));
        lv_snprintf(labels[n], 40, "反向");
        lv_snprintf(values[n++], 24, "%s", m->invert[ch] ? "开" : "关");
        lv_snprintf(labels[n], 40, "行程下限");
        lv_snprintf(values[n++], 24, "%uus", (unsigned)m->min_us[ch]);
        lv_snprintf(labels[n], 40, "行程上限");
        lv_snprintf(values[n++], 24, "%uus", (unsigned)m->max_us[ch]);
        lv_snprintf(labels[n], 40, "微调");
        lv_snprintf(values[n++], 24, "%+d", (int)m->trim[ch]);
        lv_snprintf(labels[n], 40, "EXPO");
        lv_snprintf(values[n++], 24, "%u.%02u", (unsigned)(m->expo[ch] / 1000u),
                    (unsigned)((m->expo[ch] % 1000u) / 10u));
    } else if (s_ms_tab == 1u) {
        lv_snprintf(labels[n], 40, "通道");
        lv_snprintf(values[n++], 24, "CH%u/12", (unsigned)(ch + 1u));
        lv_snprintf(labels[n], 40, "失控值");
        lv_snprintf(values[n++], 24, "%uus", (unsigned)m->failsafe_us[ch]);
    } else {
        lv_snprintf(labels[n], 40, "输出通道");
        lv_snprintf(values[n++], 24, "12");
        lv_snprintf(labels[n], 40, "输出模式");
        lv_snprintf(values[n++], 24, "待实现");
    }
    s_l2_row_count = n;
    if (s_model_sel >= n) {
        s_model_sel = 0;
    }
    for (uint8_t i = 0; i < n; i++) {
        const bool sel = (i == s_model_sel);
        lv_obj_t *row = plain(parent, sel ? UI_COLOR_SEL : UI_COLOR_CARD, 6);
        lv_obj_set_size(row, 224, 28);
        lv_obj_set_pos(row, 8, 52 + i * 32);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_border_color(row, ui_color(UI_COLOR_BORDER), 0);
        lv_obj_t *rl = text(row, labels[i], UI_COLOR_TEXT);
        lv_obj_align(rl, LV_ALIGN_LEFT_MID, 8, 0);
        lv_obj_t *vl = text(row, values[i], (s_ms_edit && sel) ? UI_COLOR_ACCENT : UI_COLOR_TEXT2);
        lv_obj_align(vl, LV_ALIGN_RIGHT_MID, -8, 0);
    }
}

static void model_page_build(void)
{
    if (s_level2 != NULL) {
        lv_obj_del(s_level2);
        s_level2 = NULL;
    }
    s_level2 = lv_obj_create(s_page_area);
    lv_obj_remove_style_all(s_level2);
    lv_obj_set_size(s_level2, 240, 300);
    lv_obj_set_style_bg_color(s_level2, ui_color(UI_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(s_level2, LV_OPA_COVER, 0);

    /* 模型管理各级页均显示 NavBar 面包屑（只有线框叶子页 游戏大厅/网络信息 不设） */
    if (s_model_view == 0) {
        navbar(s_level2, "/");
    } else if (s_model_view == 1) {
        navbar(s_level2, "/ 模型列表");
    } else if (s_model_view == 2) {
        navbar(s_level2, "/ 新建模型");
    } else {
        navbar(s_level2, "/ 模型设置");
        model_settings_build(s_level2);
        return;
    }

    char labels[8][32];
    uint8_t n = 0;
    if (s_model_view == 0) {
        lv_snprintf(labels[n++], 32, "当前: %.20s", yjc_model_current()->name);
        lv_snprintf(labels[n++], 32, "模型列表 (%u)", yjc_model_count());
        lv_snprintf(labels[n++], 32, "新建模型");
        lv_snprintf(labels[n++], 32, "模型设置");
    } else if (s_model_view == 1) {
        for (uint8_t i = 0; i < yjc_model_count() && n < 8; i++) {
            lv_snprintf(labels[n++], 32, "%s%.20s", (i == yjc_model_current_index()) ? "* " : "",
                        yjc_model_at(i)->name);
        }
    } else {
        for (uint8_t t = 0; t < YJC_TPL_COUNT && n < 8; t++) {
            lv_snprintf(labels[n++], 32, "%s", yjc_model_template_name(t));
        }
    }
    s_l2_row_count = n;
    if (s_model_sel >= n) {
        s_model_sel = 0;
    }
    for (uint8_t i = 0; i < n; i++) {
        lv_obj_t *row = plain(s_level2, i == s_model_sel ? UI_COLOR_SEL : UI_COLOR_CARD, UI_RADIUS_ROW);
        if (s_model_view == 1 || s_model_view == 2) {
            /* 模板/模型最多 7–8 行，一屏放下：32 高 + 34 步进 */
            lv_obj_set_size(row, 216, 32);
            lv_obj_set_pos(row, 12, 30 + i * 34);
        } else {
            lv_obj_set_size(row, 216, 36);
            lv_obj_set_pos(row, 12, 34 + i * 42);
        }
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_border_color(row, ui_color(UI_COLOR_BORDER), 0);
        /* 模板图标 32：当前模型 / 模型列表 / 模板选择 */
        const lv_image_dsc_t *ic = NULL;
        if (s_model_view == 0 && i == 0) {
            ic = ui_icon_tpl(yjc_model_current()->tpl, false);
        } else if (s_model_view == 1 && i < yjc_model_count()) {
            ic = ui_icon_tpl(yjc_model_at(i)->tpl, false);
        } else if (s_model_view == 2) {
            ic = ui_icon_tpl(i, false);
        }
        int tx = 8;
        if (ic != NULL) {
            lv_obj_t *im = lv_image_create(row);
            lv_image_set_src(im, ic);
            lv_obj_align(im, LV_ALIGN_LEFT_MID, 2, 0);
            tx = 38;
        }
        lv_obj_t *rl = text(row, labels[i], UI_COLOR_TEXT);
        lv_obj_align(rl, LV_ALIGN_LEFT_MID, tx, 0);
        lv_obj_t *arrow = text(row, ">", UI_COLOR_TEXT2);
        lv_obj_align(arrow, LV_ALIGN_RIGHT_MID, -8, 0);
        s_l2_rows[i] = row;
    }
}

static void level2_build(uint8_t page)
{
    s_level2_page = page;
    if (page == 0) {
        s_model_view = 0;
        s_model_sel = 0;
        s_model_back_sel = 0;
        model_page_build();
        return;
    }
    if (page == 4) {
        s_set_view = 0;
        s_set_sel = 0;
        s_set_back_sel = 0;
        settings_page_build();
        return;
    }
    if (s_level2 != NULL) {
        lv_obj_del(s_level2);
    }
    s_level2 = lv_obj_create(s_page_area);
    lv_obj_remove_style_all(s_level2);
    lv_obj_set_size(s_level2, 240, 300);
    lv_obj_set_style_bg_color(s_level2, ui_color(UI_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(s_level2, LV_OPA_COVER, 0);

    /* 模拟手柄（页 2）为目录页显示 NavBar；游戏大厅/网络信息为叶子页顶格 */
    const bool has_nav = (page == 2u);
    if (has_nav) {
        navbar(s_level2, "/");
    }

    static const char *rows[5][4] = {
        {"", "", "", ""},
        {"贪吃蛇", "打砖块", "2048", "俄罗斯方块"},
        {"USB 手柄", "蓝牙手柄", "按键映射", "PC 联机"},
        {"WiFi", "天气", "NTP 时间", ""},
        {"校准", "绑定管理", "显示设置", "关于"},
    };
    for (int i = 0; i < 4; i++) {
        const char *label = rows[page][i];
        if (label[0] == '\0') {
            continue;
        }
        lv_obj_t *row = plain(s_level2, UI_COLOR_CARD, UI_RADIUS_ROW);
        lv_obj_set_size(row, 216, 36);
        lv_obj_set_pos(row, 12, (has_nav ? 34 : 8) + i * 42);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_border_color(row, ui_color(UI_COLOR_BORDER), 0);
        lv_obj_t *rl = text(row, label, UI_COLOR_TEXT);
        lv_obj_align(rl, LV_ALIGN_LEFT_MID, 8, 0);
        lv_obj_t *arrow = text(row, ">", UI_COLOR_TEXT2);
        lv_obj_align(arrow, LV_ALIGN_RIGHT_MID, -8, 0);
    }
}

/* 模型管理页按键；返回 true 表示已处理 */
static bool model_settings_key(uint8_t key_id)
{
    yjc_model_t *m = yjc_model_edit(yjc_model_current_index());
    if (m == NULL) {
        return true;
    }
    const uint8_t rows = model_settings_row_count();
    const uint8_t ch = s_ms_ch;
    if (s_ms_edit) {
        if (key_id == YJC_KEY_LEFT_ID || key_id == YJC_KEY_RIGHT_ID) {
            int dir = (key_id == YJC_KEY_RIGHT_ID) ? 1 : -1;
            if (s_ms_tab == 0u) {
                switch (s_model_sel) {
                case 0:
                    s_ms_ch = (uint8_t)((ch + 12u + dir) % 12u);
                    break;
                case 1:
                    m->source[ch] = (uint8_t)((m->source[ch] + 12 + dir) % 12);
                    break;
                case 2:
                    m->invert[ch] = m->invert[ch] ? 0 : 1;
                    break;
                case 3: {
                    int v = (int)m->min_us[ch] + dir * 50;
                    if (v < 1000) {
                        v = 1000;
                    }
                    if (v >= (int)m->max_us[ch]) {
                        v = (int)m->max_us[ch] - 50;
                    }
                    m->min_us[ch] = (uint16_t)v;
                    break;
                }
                case 4: {
                    int v = (int)m->max_us[ch] + dir * 50;
                    if (v > 2000) {
                        v = 2000;
                    }
                    if (v <= (int)m->min_us[ch]) {
                        v = (int)m->min_us[ch] + 50;
                    }
                    m->max_us[ch] = (uint16_t)v;
                    break;
                }
                case 5: {
                    int v = (int)m->trim[ch] + dir * 5;
                    if (v > 100) {
                        v = 100;
                    }
                    if (v < -100) {
                        v = -100;
                    }
                    m->trim[ch] = (int16_t)v;
                    break;
                }
                default: {
                    int v = (int)m->expo[ch] + dir * 100;
                    if (v < 0) {
                        v = 0;
                    }
                    if (v > 1000) {
                        v = 1000;
                    }
                    m->expo[ch] = (uint16_t)v;
                    break;
                }
                }
            } else if (s_ms_tab == 1u) {
                if (s_model_sel == 0u) {
                    s_ms_ch = (uint8_t)((ch + 12u + dir) % 12u);
                } else {
                    int v = (int)m->failsafe_us[ch] + dir * 50;
                    if (v < 1000) {
                        v = 1000;
                    }
                    if (v > 2000) {
                        v = 2000;
                    }
                    m->failsafe_us[ch] = (uint16_t)v;
                }
            }
            model_page_build();
            return true;
        }
        if (key_id == YJC_KEY_A_ID || key_id == YJC_KEY_B_ID) {
            s_ms_edit = false;
            (void)yjc_model_save();
            log_add("操作: 模型设置");
            model_page_build();
        }
        return true;
    }
    if (key_id == YJC_KEY_LEFT_ID || key_id == YJC_KEY_RIGHT_ID) {
        s_ms_tab = (uint8_t)((s_ms_tab + (key_id == YJC_KEY_RIGHT_ID ? 1u : 2u)) % 3u);
        s_model_sel = 0;
        model_page_build();
        return true;
    }
    if (key_id == YJC_KEY_UP_ID || key_id == YJC_KEY_DOWN_ID) {
        if (rows > 0u) {
            if (key_id == YJC_KEY_DOWN_ID) {
                s_model_sel = (uint8_t)((s_model_sel + 1u) % rows);
            } else {
                s_model_sel = (uint8_t)((s_model_sel + rows - 1u) % rows);
            }
            model_page_build();
        }
        return true;
    }
    if (key_id == YJC_KEY_A_ID) {
        if (s_ms_tab != 2u && rows > 0u) {
            s_ms_edit = true;
            model_page_build();
        }
        return true;
    }
    if (key_id == YJC_KEY_B_ID) {
        (void)yjc_model_save();
        s_ms_edit = false;
        s_model_view = 0;
        s_model_sel = s_model_back_sel;
        model_page_build();
        return true;
    }
    return true;
}

/* 模型管理页按键；返回 true 表示已处理 */
static bool model_page_key(uint8_t key_id)
{
    if (s_model_view == 3u) {
        return model_settings_key(key_id);
    }
    if (key_id == YJC_KEY_DOWN_ID) {
        if (s_l2_row_count > 0u) {
            s_model_sel = (uint8_t)((s_model_sel + 1u) % s_l2_row_count);
            model_page_build();
        }
        return true;
    }
    if (key_id == YJC_KEY_UP_ID) {
        if (s_l2_row_count > 0u) {
            s_model_sel = (uint8_t)((s_model_sel + s_l2_row_count - 1u) % s_l2_row_count);
            model_page_build();
        }
        return true;
    }
    if (key_id == YJC_KEY_A_ID) {
        if (s_model_view == 0) {
            if (s_model_sel >= 1u && s_model_sel <= 3u) {
                s_model_back_sel = s_model_sel;
                if (s_model_sel == 1u) {
                    s_model_view = 1;
                } else if (s_model_sel == 2u) {
                    s_model_view = 2;
                } else {
                    s_model_view = 3;
                    s_ms_tab = 0;
                    s_ms_ch = 0;
                    s_ms_edit = false;
                }
                s_model_sel = 0;
                model_page_build();
            }
        } else if (s_model_view == 1) {
            if (s_l2_row_count > 0u) {
                (void)yjc_model_select(s_model_sel);
                log_add("操作: 切换模型");
            }
            s_model_view = 0;
            s_model_sel = s_model_back_sel;
            model_page_build();
        } else if (s_model_view == 2) {
            uint8_t idx = 0;
            if (yjc_model_create((uint8_t)s_model_sel, NULL, &idx) == ESP_OK) {
                log_add("操作: 新建模型");
                (void)yjc_model_select(idx);
                s_model_view = 1;
                s_model_sel = idx < 8 ? idx : 0;
            }
            model_page_build();
        }
        return true;
    }
    if (s_model_view == 1 && (key_id == YJC_KEY_X_ID || key_id == YJC_KEY_Y_ID)) {
        if (key_id == YJC_KEY_X_ID) {
            if (yjc_model_delete(s_model_sel) == ESP_OK) {
                log_add("操作: 删除模型");
            }
        } else {
            yjc_model_t *m = yjc_model_edit(s_model_sel);
            if (m != NULL) {
                lv_snprintf(m->name, sizeof(m->name), "%s %02u", yjc_model_template_name(m->tpl),
                            (unsigned)((s_model_sel + 2u) % 99u));
                (void)yjc_model_save();
            }
        }
        if (s_model_sel >= yjc_model_count()) {
            s_model_sel = 0;
        }
        model_page_build();
        return true;
    }
    if (key_id == YJC_KEY_B_ID) {
        if (s_model_view != 0) {
            s_model_view = 0;
            s_model_sel = s_model_back_sel;
            model_page_build();
            return true;
        }
        return false; /* 主视图：交给外层返回一级菜单 */
    }
    return true;
}

static lv_obj_t *page_row_sized(lv_obj_t *parent, int y, const char *label, const char *value, bool sel, int h)
{
    lv_obj_t *row = plain(parent, sel ? UI_COLOR_SEL : UI_COLOR_CARD, UI_RADIUS_ROW);
    lv_obj_set_size(row, 216, h);
    lv_obj_set_pos(row, 12, y);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_border_color(row, ui_color(UI_COLOR_BORDER), 0);
    lv_obj_t *rl = text(row, label, UI_COLOR_TEXT);
    lv_obj_align(rl, LV_ALIGN_LEFT_MID, 8, 0);
    if (value != NULL && value[0] != '\0') {
        lv_obj_t *vl = text(row, value, UI_COLOR_TEXT2);
        lv_obj_align(vl, LV_ALIGN_RIGHT_MID, -8, 0);
    }
    return row;
}

static lv_obj_t *page_row_at(lv_obj_t *parent, int y, const char *label, const char *value, bool sel)
{
    return page_row_sized(parent, y, label, value, sel, 30);
}

static lv_obj_t *page_row(lv_obj_t *parent, uint8_t idx, const char *label, const char *value, bool sel, int top)
{
    return page_row_at(parent, top + idx * 34, label, value, sel);
}

static void log_add(const char *what)
{
    uint32_t sec = (uint32_t)(esp_timer_get_time() / 1000000);
    uint8_t slot = (uint8_t)(s_log_n % FAULT_LOG_CAP);
    lv_snprintf(s_log[slot], sizeof(s_log[slot]), "%02u:%02u %s", (unsigned)((sec / 60u) % 100u), (unsigned)(sec % 60u),
                what);
    s_log_n++;
}

static void settings_page_build(void)
{
    if (s_level2 != NULL) {
        lv_obj_del(s_level2);
        s_level2 = NULL;
    }
    s_level2 = lv_obj_create(s_page_area);
    lv_obj_remove_style_all(s_level2);
    lv_obj_set_size(s_level2, 240, 300);
    lv_obj_set_style_bg_color(s_level2, ui_color(UI_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(s_level2, LV_OPA_COVER, 0);

    /* 系统设置各级子页均显示面包屑 */
    const char *path = "/";
    if (s_set_view == 1u) {
        if (s_cal_step >= 2u && s_cal_step <= 7u) {
            path = s_cal_axis < 4u ? "/ 校准 / 摇杆" : "/ 校准 / 旋钮";
        } else {
            path = "/ 校准";
        }
    } else if (s_set_view == 2u) {
        path = "/ 绑定管理";
    } else if (s_set_view == 3u) {
        path = "/ 显示设置";
    } else if (s_set_view == 4u) {
        path = "/ 系统信息";
    } else if (s_set_view == 5u) {
        path = "/ 关于";
    } else if (s_set_view == 6u) {
        path = "/ 恢复出厂";
    } else if (s_set_view == 7u) {
        path = "/ 故障日志";
    }
    navbar(s_level2, path);
    const int row_top = 30;

    char labels[8][40];
    char values[8][24];
    uint8_t n = 0;
    memset(values, 0, sizeof(values));
    if (s_set_view == 0) {
        lv_snprintf(labels[n], 40, "校准");
        lv_snprintf(values[n++], 24, ">");
        lv_snprintf(labels[n], 40, "绑定管理");
        lv_snprintf(values[n++], 24, ">");
        lv_snprintf(labels[n], 40, "显示设置");
        lv_snprintf(values[n++], 24, ">");
        lv_snprintf(labels[n], 40, "系统信息");
        lv_snprintf(values[n++], 24, ">");
        lv_snprintf(labels[n], 40, "故障日志");
        lv_snprintf(values[n++], 24, ">");
        lv_snprintf(labels[n], 40, "恢复出厂");
        lv_snprintf(values[n++], 24, ">");
        lv_snprintf(labels[n], 40, "关于");
        lv_snprintf(values[n++], 24, ">");
    } else if (s_set_view == 1) {
        if (s_cal_step == 0) {
            lv_snprintf(labels[n++], 40, "摇杆/旋钮校准");
            lv_snprintf(labels[n++], 40, "A 开始  B 取消");
        } else if (s_cal_step == 1) {
            lv_snprintf(labels[n++], 40, "请松开摇杆 采集中...");
        } else if (s_cal_step >= 2 && s_cal_step <= 7) {
            lv_snprintf(labels[n++], 40, "轴%u 推满行程", s_cal_axis + 1u);
            lv_snprintf(labels[n++], 40, "按 A 记录  B 取消");
        } else {
            lv_snprintf(labels[n++], 40, "校准已保存");
            lv_snprintf(labels[n++], 40, "A 返回");
        }
    } else if (s_set_view == 2) {
        yjc_link_status_t lk;
        (void)yjc_link_status(&lk);
        static const char *bn[5] = {"空闲", "进行中", "成功", "超时", "错误"};
        lv_snprintf(labels[n], 40, "状态");
        lv_snprintf(values[n++], 24, "%s", bn[lk.bind < 5 ? lk.bind : 0]);
        lv_snprintf(labels[n], 40, "已保存");
        lv_snprintf(values[n++], 24, "%s", lk.bind_stored ? "是" : "否");
        lv_snprintf(labels[n++], 40, "A 发起绑定");
    } else if (s_set_view == 3) {
        /* 分组：显示（背光/背光超时）、反馈（震动静音/按键音）、界面（新手友好/DEBUG/状态灯/亮度） */
        lv_snprintf(labels[n], 40, "背光");
        lv_snprintf(values[n++], 24, "%s", s_backlight ? "开" : "关");
        lv_snprintf(labels[n], 40, "背光超时");
        if (s_bl_timeout_s == 0u) {
            lv_snprintf(values[n++], 24, "关");
        } else {
            lv_snprintf(values[n++], 24, "%us", s_bl_timeout_s);
        }
        lv_snprintf(labels[n], 40, "震动静音");
        lv_snprintf(values[n++], 24, "%s", s_muted ? "开" : "关");
        lv_snprintf(labels[n], 40, "按键音");
        lv_snprintf(values[n++], 24, "%s", s_beep ? "开" : "关");
        lv_snprintf(labels[n], 40, "新手友好");
        lv_snprintf(values[n++], 24, "%s", s_newbie ? "开" : "关");
        lv_snprintf(labels[n], 40, "DEBUG页面");
        lv_snprintf(values[n++], 24, "%s", s_debug_page ? "开" : "关");
        lv_snprintf(labels[n], 40, "状态灯");
        lv_snprintf(values[n++], 24, "%s", s_led_on ? "开" : "关");
        static const char *bri_names[YJC_LED_BRI_COUNT] = {"低", "中", "高"};
        lv_snprintf(labels[n], 40, "状态灯亮度");
        lv_snprintf(values[n++], 24, "%s", bri_names[s_led_bri < YJC_LED_BRI_COUNT ? s_led_bri : YJC_LED_BRI_MID]);
    } else if (s_set_view == 4) {
        yjc_link_status_t lk;
        yjc_power_snapshot_t pw;
        (void)yjc_link_status(&lk);
        (void)yjc_power_snapshot(&pw);
        lv_snprintf(labels[n], 40, "固件");
        lv_snprintf(values[n++], 24, "v0.1.0");
        lv_snprintf(labels[n], 40, "协议");
        lv_snprintf(values[n++], 24, "v%u", (unsigned)YJ_PROTOCOL_VERSION);
        lv_snprintf(labels[n], 40, "电量");
        lv_snprintf(values[n++], 24, "%u%% %umV", pw.level, pw.mv);
        lv_snprintf(labels[n], 40, "链路");
        lv_snprintf(values[n++], 24, "tx%lu rx%lu", (unsigned long)lk.tx, (unsigned long)lk.rx);
        lv_snprintf(labels[n], 40, "LQ");
        lv_snprintf(values[n++], 24, "%u/%u %s", lk.lq_down, lk.lq_up, lk.up ? "在线" : "搜索");
        lv_snprintf(labels[n], 40, "模型");
        lv_snprintf(values[n++], 24, "%u", yjc_model_count());
    } else if (s_set_view == 5) {
        lv_snprintf(labels[n++], 40, "YUJ 遥控终端");
        lv_snprintf(labels[n++], 40, "ESP32-S3 / LVGL 9.6");
        lv_snprintf(labels[n++], 40, "个人 DIY 项目");
    } else if (s_set_view == 6) {
        lv_snprintf(labels[n++], 40, "清模型/绑定/校准?");
        lv_snprintf(labels[n++], 40, "A 确认  B 取消");
    } else {
        for (uint8_t i = 0; i < 7u && (int)s_log_n - 1 - (int)i >= 0; i++) {
            int idx = (int)((s_log_n + FAULT_LOG_CAP - 1u - i) % FAULT_LOG_CAP);
            lv_snprintf(labels[n++], 40, "%s", s_log[idx]);
        }
        if (n == 0u) {
            lv_snprintf(labels[n++], 40, "暂无记录");
        }
    }
    s_set_count = n;
    if (s_set_sel >= n) {
        s_set_sel = 0;
    }
    if (s_set_view == 3u) {
        static const char *groups[3] = {"显示", "反馈", "界面"};
        static const int grp_y[3] = {24, 98, 172};
        static const int row_y[3] = {42, 116, 190};
        static const uint8_t row_cnt[3] = {2, 2, 4};
        uint8_t idx = 0;
        for (uint8_t g = 0; g < 3u; g++) {
            lv_obj_t *gl = text(s_level2, groups[g], UI_COLOR_TEXT2);
            lv_obj_set_pos(gl, 12, grp_y[g]);
            for (uint8_t j = 0; j < row_cnt[g]; j++) {
                s_set_rows[idx] =
                    page_row_sized(s_level2, row_y[g] + j * 26, labels[idx], values[idx], idx == s_set_sel, 24);
                idx++;
            }
        }
    } else {
        for (uint8_t i = 0; i < n; i++) {
            s_set_rows[i] = page_row(s_level2, i, labels[i], values[i], i == s_set_sel, row_top);
        }
    }
}

static void cfg_set_u8(const char *key, uint8_t v)
{
    nvs_handle_t h;
    if (nvs_open(YJC_NVS_CFG, NVS_READWRITE, &h) == ESP_OK) {
        (void)nvs_set_u8(h, key, v);
        (void)nvs_commit(h);
        nvs_close(h);
    }
}

static uint8_t cfg_get_u8(const char *key, uint8_t def)
{
    nvs_handle_t h;
    uint8_t v = def;
    if (nvs_open(YJC_NVS_CFG, NVS_READONLY, &h) == ESP_OK) {
        (void)nvs_get_u8(h, key, &v);
        nvs_close(h);
    }
    return v;
}

static void factory_reset(void)
{
    nvs_handle_t h;
    if (nvs_open(YJC_NVS_MODEL, NVS_READWRITE, &h) == ESP_OK) {
        (void)nvs_erase_all(h);
        (void)nvs_commit(h);
        nvs_close(h);
    }
    if (nvs_open(YJC_NVS_CFG, NVS_READWRITE, &h) == ESP_OK) {
        (void)nvs_erase_all(h);
        (void)nvs_commit(h);
        nvs_close(h);
    }
    vTaskDelay(pdMS_TO_TICKS(200));
    esp_restart();
}

static bool settings_page_key(uint8_t key_id)
{
    if (key_id == YJC_KEY_DOWN_ID || key_id == YJC_KEY_UP_ID) {
        if (s_set_count > 0u) {
            if (key_id == YJC_KEY_DOWN_ID) {
                s_set_sel = (uint8_t)((s_set_sel + 1u) % s_set_count);
            } else {
                s_set_sel = (uint8_t)((s_set_sel + s_set_count - 1u) % s_set_count);
            }
            settings_page_build();
        }
        return true;
    }
    if (key_id == YJC_KEY_A_ID) {
        if (s_set_view == 0) {
            if (s_set_sel <= 6u) {
                s_set_back_sel = s_set_sel;
            }
            if (s_set_sel == 0) {
                s_set_view = 1;
                s_cal_step = 0;
            } else if (s_set_sel == 1) {
                s_set_view = 2;
            } else if (s_set_sel == 2) {
                s_set_view = 3;
            } else if (s_set_sel == 3) {
                s_set_view = 4;
            } else if (s_set_sel == 4) {
                s_set_view = 7;
            } else if (s_set_sel == 5) {
                s_set_view = 6;
            } else if (s_set_sel == 6) {
                s_set_view = 5;
            }
            s_set_sel = 0;
            settings_page_build();
        } else if (s_set_view == 1) {
            if (s_cal_step == 0) {
                yjc_input_calib_start_zero(2000u);
                s_cal_step = 1;
            } else if (s_cal_step >= 2 && s_cal_step <= 7) {
                int16_t mn = 0, mx = 0;
                yjc_input_calib_end_range(s_cal_axis, &mn, &mx);
                if (mn < mx) {
                    yjc_input_calib_set_axis_range(s_cal_axis, mn, mx);
                }
                s_cal_axis++;
                if (s_cal_axis >= YJC_AXIS_COUNT) {
                    if (yjc_input_calib_save() == ESP_OK) {
                        log_add("操作: 校准保存");
                    }
                    s_cal_step = 8;
                } else {
                    yjc_input_calib_begin_range(s_cal_axis);
                }
            } else if (s_cal_step == 8) {
                s_set_view = 0;
                s_set_sel = s_set_back_sel;
            }
            settings_page_build();
        } else if (s_set_view == 2) {
            if (yjc_link_bind_start() == ESP_OK) {
                log_add("操作: 发起绑定");
            }
            settings_page_build();
        } else if (s_set_view == 3) {
            if (s_set_sel == 0) {
                s_backlight = !s_backlight;
                (void)io_backlight_set(s_backlight);
            } else if (s_set_sel == 1) {
                s_bl_timeout_s = (s_bl_timeout_s == 0u) ? 30u : ((s_bl_timeout_s == 30u) ? 60u : 0u);
                cfg_set_u8("blto", s_bl_timeout_s == 0u ? 0u : (s_bl_timeout_s == 30u ? 30u : 60u));
            } else if (s_set_sel == 2) {
                s_muted = !s_muted;
                yjc_feedback_set_mute(s_muted);
                cfg_set_u8("mute", s_muted ? 1u : 0u);
            } else if (s_set_sel == 3) {
                s_beep = !s_beep;
                yjc_feedback_set_key_beep(s_beep);
                cfg_set_u8("beep", s_beep ? 1u : 0u);
            } else if (s_set_sel == 4) {
                s_newbie = !s_newbie;
                ui_hint_set_persistent(s_newbie);
                cfg_set_u8("newbie", s_newbie ? 1u : 0u);
            } else if (s_set_sel == 5) {
                s_debug_page = !s_debug_page;
                cfg_set_u8("dbgpage", s_debug_page ? 1u : 0u);
                if (!s_debug_page && s_main_mode == MODE_DEBUG) {
                    s_main_mode = MODE_MAIN_A;
                }
            } else if (s_set_sel == 6) {
                s_led_on = !s_led_on;
                yjc_led_set_enabled(s_led_on);
                cfg_set_u8(YJC_NVS_KEY_LED_ON, s_led_on ? 1u : 0u);
            } else if (s_set_sel == 7) {
                s_led_bri = (uint8_t)((s_led_bri + 1u) % YJC_LED_BRI_COUNT);
                yjc_led_set_brightness((yjc_led_brightness_t)s_led_bri);
                cfg_set_u8(YJC_NVS_KEY_LED_BRI, s_led_bri);
            }
            log_add("操作: 显示设置");
            settings_page_build();
        } else if (s_set_view == 6) {
            log_add("操作: 恢复出厂");
            factory_reset();
        }
        return true;
    }
    if (key_id == YJC_KEY_B_ID) {
        if (s_set_view != 0) {
            if (s_set_view == 1 && s_cal_step >= 2 && s_cal_step <= 7) {
                yjc_input_calib_end_range(s_cal_axis, NULL, NULL);
            }
            s_set_view = 0;
            s_set_sel = s_set_back_sel;
            settings_page_build();
            return true;
        }
        return false; /* 主视图：交给外层返回一级菜单 */
    }
    return true;
}

static void settings_page_tick(void)
{
    extern uint32_t xTaskGetTickCount(void);
    uint32_t now_s = xTaskGetTickCount() / 1000u;
    if (s_set_view == 2 && now_s != s_refresh_s) {
        s_refresh_s = now_s;
        settings_page_build();
    }
    if (s_set_view == 1 && s_cal_step == 1 && yjc_input_calib_zero_done()) {
        s_cal_step = 2;
        s_cal_axis = 0;
        yjc_input_calib_begin_range(0);
        settings_page_build();
    }
}

static void show_mode(ui_mode_t m)
{
    s_mode = m;
    if (m == MODE_MAIN_A || m == MODE_MAIN_B || m == MODE_DEBUG) {
        s_main_mode = m;
    }
    lv_obj_set_hidden(s_main_a, m != MODE_MAIN_A);
    lv_obj_set_hidden(s_main_b, m != MODE_MAIN_B);
    if (s_debug != NULL) {
        lv_obj_set_hidden(s_debug, m != MODE_DEBUG);
    }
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
    if (base == YJC_EVENT_LINK) {
        if (event_id == YJC_LINK_DOWN) {
            log_add("故障: 链路断开");
        } else if (event_id == YJC_BIND_OK) {
            log_add("操作: 绑定成功");
        } else {
            log_add("故障: 绑定超时");
        }
    } else if (base == YJC_EVENT_POWER) {
        if (event_id == YJC_BATT_LOW) {
            log_add("故障: 电池低");
        } else if (event_id == YJC_BATT_CRITICAL) {
            log_add("故障: 电池严重低");
        }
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
    if (s_orig_log_vprintf == NULL) {
        s_orig_log_vprintf = esp_log_set_vprintf(debug_log_vprintf);
    }
    ui_hint_set_persistent(s_newbie);
    yjc_feedback_set_mute(s_muted);
    yjc_feedback_set_key_beep(s_beep);
    (void)esp_event_handler_register(YJC_EVENT_LINK, ESP_EVENT_ANY_ID, on_log_event, NULL);
    (void)esp_event_handler_register(YJC_EVENT_POWER, ESP_EVENT_ANY_ID, on_log_event, NULL);
    (void)esp_event_handler_register(YJC_EVENT_INPUT, ESP_EVENT_ANY_ID, on_log_event, NULL);
    lv_obj_t *scr = lv_scr_act();
    lv_obj_set_style_bg_color(scr, ui_color(UI_COLOR_BG), 0);

    ui_statusbar_create(&s_sb, scr);

    s_page_area = lv_obj_create(scr);
    lv_obj_remove_style_all(s_page_area);
    lv_obj_set_size(s_page_area, 240, 300);
    lv_obj_set_pos(s_page_area, 0, UI_STATUS_H);

    main_a_build(s_page_area);
    main_b_build(s_page_area);
    debug_page_build(s_page_area);
    menu_build(s_page_area);

    ui_hint_create(scr);
    show_mode(MODE_MAIN_A);
    menu_show_page(0);
    ui_hint_show("Menu 菜单    View 主页切换");
    log_add("操作: 开机");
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
    (void)io_backlight_set(true);
}

void ui_pages_tick(void)
{
    if (s_bl_timeout_s > 0u) {
        int64_t idle_us = esp_timer_get_time() - s_last_activity_us;
        if (idle_us > (int64_t)s_bl_timeout_s * 1000000) {
            (void)io_backlight_set(false);
        }
    }
    if (s_mode == MODE_LEVEL2 && s_level2_page == 4) {
        settings_page_tick();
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

    if (s_mode == MODE_MAIN_A) {
        static uint8_t s_tpl_shown = 0xFF;
        const yjc_model_t *cur = yjc_model_current();
        if (cur->tpl != s_tpl_shown) {
            s_tpl_shown = cur->tpl;
            lv_image_set_src(s_model_img, ui_icon_tpl(cur->tpl, true));
        }
        text_update(s_model_lbl, cur->name);
        text_update(s_link_lbl, lk.up ? "在线" : "搜索");
        lv_color_t lk_col = ui_color(lk.up ? UI_COLOR_GREEN : UI_COLOR_TEXT2);
        if (!lv_color_eq(lv_obj_get_style_text_color(s_link_lbl, 0), lk_col)) {
            lv_obj_set_style_text_color(s_link_lbl, lk_col, 0);
        }
        for (int i = 0; i < 4; i++) {
            /* 快照语义：+1 = 上、0 = 中、-1 = 下；滑块 y 相对轨道 3/18/32 */
            int ty;
            if (k_lev_2pos[i]) {
                ty = (in.switches[i] < 0) ? 32 : 3;
            } else {
                int pos = 1 - in.switches[i];
                ty = pos == 0 ? 3 : (pos == 1 ? 18 : 32);
            }
            if (lv_obj_get_y(s_lev_thumb[i]) != ty) {
                lv_obj_set_pos(s_lev_thumb[i], 3, ty);
            }
        }
        for (int i = 0; i < 2; i++) {
            /* 旋钮 0..1000 → 0..100（四舍五入，端点抖动不会在 99/100 间跳） */
            int v = (in.axes[YJC_AXIS_KNOB_L + i] + 5) / 10;
            if (lv_arc_get_value(s_knob_arc[i]) != v) {
                knob_set(i, v);
            }
        }
        int x0 = in.axes[0] * 32 / 1000;
        int y0 = -in.axes[1] * 32 / 1000; /* 轴 Y 上正下负，屏幕坐标向下为正 */
        int x1 = in.axes[2] * 32 / 1000;
        int y1 = -in.axes[3] * 32 / 1000;
        int nx[2] = {24 + 36 + x0, 135 + 36 + x1};
        int ny[2] = {183 + 36 + y0, 183 + 36 + y1};
        for (int i = 0; i < 2; i++) {
            if (lv_obj_get_x(s_stick_dot[i]) != nx[i] || lv_obj_get_y(s_stick_dot[i]) != ny[i]) {
                lv_obj_set_pos(s_stick_dot[i], nx[i], ny[i]);
            }
        }
    } else if (s_mode == MODE_MAIN_B) {
        static uint8_t s_b_tpl_shown = 0xFF;
        const yjc_model_t *cur = yjc_model_current();
        if (cur->tpl != s_b_tpl_shown) {
            s_b_tpl_shown = cur->tpl;
            main_b_layout_channels(yjc_model_template_channel_count(cur->tpl));
        }
        const uint8_t lq[2] = {lk.lq_down, lk.lq_up};
        for (int i = 0; i < 2; i++) {
            if (lv_arc_get_value(s_lq_arc[i]) != (int32_t)lq[i]) {
                lv_arc_set_value(s_lq_arc[i], (int32_t)lq[i]);
            }
            char lb[8];
            lv_snprintf(lb, sizeof(lb), "%u%%", (unsigned)lq[i]);
            text_update(s_lq_lbl[i], lb);
        }
        char b[32];
        lv_snprintf(b, sizeof(b), "TX %u.%02uV  RX --", pw.mv / 100, pw.mv % 100);
        text_update(s_v_lbl, b);
        uint16_t ch[YJC_MODEL_CHANNELS];
        if (yjc_model_apply_channels(ch)) {
            for (int i = 0; i < 12; i++) {
                if (lv_bar_get_value(s_ch_bar[i]) != ch[i]) {
                    lv_bar_set_value(s_ch_bar[i], ch[i], LV_ANIM_OFF);
                }
            }
        }
    }
}

static void leave_level2_cleanup(void)
{
    if (s_level2_page == 0 && s_model_view == 3) {
        (void)yjc_model_save(); /* 通道/失控值编辑中途离开也落盘 */
    }
    if (s_level2_page == 4 && s_set_view == 1 && s_cal_step >= 2 && s_cal_step <= 7) {
        yjc_input_calib_end_range(s_cal_axis, NULL, NULL); /* 取消未完成的行程采集 */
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
    ui_hint_show("Menu 菜单    View 主页切换");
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
    if (event_id != YJC_KEY_DOWN) {
        return;
    }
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
        if (key_id == YJC_KEY_VIEW_ID) {
            show_mode(MODE_MAIN_B);
            ui_hint_show("Menu 菜单    View 主页切换");
        }
        break;
    case MODE_MAIN_B:
        if (key_id == YJC_KEY_VIEW_ID) {
            show_mode(s_debug_page ? MODE_DEBUG : MODE_MAIN_A);
            ui_hint_show("Menu 菜单    View 主页切换");
        }
        break;
    case MODE_DEBUG:
        if (key_id == YJC_KEY_VIEW_ID) {
            show_mode(MODE_MAIN_A);
            ui_hint_show("Menu 菜单    View 主页切换");
        } else if (key_id == YJC_KEY_UP_ID || key_id == YJC_KEY_DOWN_ID) {
            lv_obj_scroll_by(s_debug_scroll, 0, key_id == YJC_KEY_UP_ID ? -22 : 22, LV_ANIM_OFF);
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
    case MODE_LEVEL2:
        if (s_level2_page == 4 && settings_page_key(key_id)) {
            ui_hint_show(s_set_view == 0 ? "↑↓ 选择  A 进入  B 返回" : "↑↓ 选择  A 确认  B 返回");
            break;
        }
        if (s_level2_page == 0 && model_page_key(key_id)) {
            if (s_model_view == 3u) {
                ui_hint_show(s_ms_edit ? "←→ 调整  A 确认" : "←→ 页签  ↑↓ 选择  A 编辑  B 返回");
            } else {
                ui_hint_show(s_model_view == 0 ? "↑↓ 选择  A 进入  B 返回" : "↑↓ 选择  A 确认  B 返回");
            }
            break;
        }
        if (key_id == YJC_KEY_B_ID) {
            go_menu_root(); /* 二级主视图 B = 返回一级菜单 */
        }
        break;
    default:
        break;
    }
}
