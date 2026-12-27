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
#include "board.h"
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

typedef enum { MODE_MAIN_A = 0, MODE_MAIN_B, MODE_DEBUG, MODE_MENU, MODE_LEVEL2 } ui_mode_t;

#define MENU_PAGES 5
static const char *k_menu_titles[MENU_PAGES] = {"模型管理", "游戏大厅", "模拟手柄", "网络信息", "系统设置"};
/* 拨杆物理布局 2-3-3-2（左→右）：LEV1/LEV4 为 2 档，LEV2/LEV3 为 3 档 */
static const bool k_lev_2pos[4] = {true, false, false, true};

static ui_mode_t s_mode = MODE_MAIN_A;
static ui_mode_t s_main_mode = MODE_MAIN_A; /* 最近一次停留的 A/B 主界面，供菜单 View 直达 */
static uint8_t s_menu_page;
static uint8_t s_level2_page;
static uint8_t s_model_view; /* 0 主 / 1 列表 / 2 模板 / 3 设置 / 4 重命名 */
static uint8_t s_model_sel;
static uint8_t s_model_back_sel; /* 返回模型管理主视图时恢复的焦点行 */
#define MODEL_RENAME_ROWS 5u
#define MODEL_RENAME_COLS 8u
static char s_model_rename_buf[YJC_MODEL_NAME_MAX];
static uint8_t s_model_rename_row;
static uint8_t s_model_rename_col;
static lv_obj_t *s_rename_cells[MODEL_RENAME_ROWS][MODEL_RENAME_COLS];
static lv_obj_t *s_rename_name_lbl;
static uint8_t s_ms_tab; /* 模型设置页签：0 通道 / 1 失控 / 2 输出 / 3 绑定 */
static uint8_t s_ms_ch;  /* 模型设置当前通道 0..11 */
static bool s_ms_edit;   /* 模型设置编辑态 */
static lv_obj_t *s_l2_rows[8];
static uint8_t s_l2_row_count;

static void settings_page_build(void);
static bool settings_page_key(uint8_t key_id);
static void settings_page_tick(void);
static void model_page_build(void);
static void model_page_tick(void);
static void log_add(const char *what);
static void row_set_selected(lv_obj_t *row, bool sel);
static void row_set_value(lv_obj_t *row, const char *value);
static void row_set_value_color(lv_obj_t *row, uint32_t color);
static void model_rows_set_sel(uint8_t old_sel, uint8_t new_sel);
static void diag_rebuild(void);

/* 系统设置页 */
static uint8_t s_set_view; /* 0 主 / 1 设备检测&校准 / 3 功能 / 4 关于 / 5 存储空间 / 6 复位确认 / 7 故障日志 */
static uint8_t s_set_sel;
static uint8_t s_set_back_sel; /* 返回系统设置主视图时恢复的焦点行 */
static lv_obj_t *s_set_rows[8];
static uint8_t s_set_count;

/* 设备检测&校准页：设备列表 → 设备详情 → 检测 或 校准向导 */
typedef enum {
    DIAG_GROUP_INPUT = 0,
    DIAG_GROUP_DISPLAY,
    DIAG_GROUP_SENSOR,
    DIAG_GROUP_COMM,
    DIAG_GROUP_COUNT
} diag_group_t;

typedef enum {
    DIAG_DEV_STICKS = 0,
    DIAG_DEV_KNOBS,
    DIAG_DEV_SWITCHES,
    DIAG_DEV_KEYS,
    DIAG_DEV_DISPLAY,
    DIAG_DEV_RGB,
    DIAG_DEV_SPEAKER,
    DIAG_DEV_MOTOR,
    DIAG_DEV_MPU,
    DIAG_DEV_BATTERY,
    DIAG_DEV_CHARGE,
    DIAG_DEV_NVS,
    DIAG_DEV_TCA,
    DIAG_DEV_ADS,
    DIAG_DEV_RF,
    DIAG_DEV_COUNT
} diag_dev_t;

typedef enum { DIAG_ST_UNKNOWN = 0, DIAG_ST_NORMAL, DIAG_ST_ABNORMAL } diag_status_t;

typedef enum {
    DIAG_STATE_LIST = 0,
    DIAG_STATE_DETAIL,
    DIAG_STATE_CHECK,
    DIAG_STATE_KEYS,
    DIAG_STATE_DISPLAY,
    DIAG_STATE_AXIS_CAL,
    DIAG_STATE_BAT_CAL,
    DIAG_STATE_MPU_CAL,
} diag_state_t;

typedef struct {
    uint8_t group;
    const char *label;
    bool calibratable;
} diag_dev_meta_t;

static const char *const k_diag_group_names[DIAG_GROUP_COUNT] = {"输入", "显示与反馈", "传感与电源", "通信与存储"};
static const diag_dev_meta_t k_diag_devs[DIAG_DEV_COUNT] = {
    {0, "摇杆", true},     {0, "旋钮", true},         {0, "拨杆", false},     {0, "按键矩阵", false},
    {1, "显示屏", false},  {1, "LOGO RGB 灯", false}, {1, "喇叭", false},     {1, "震动电机", false},
    {2, "MPU6050", true},  {2, "电池采样", true},     {2, "充电状态", false}, {3, "NVS", false},
    {3, "TCA9555", false}, {3, "ADS7828", false},     {3, "nRF24", false},
};
static const char *const k_diag_key_names[YJC_KEY_COUNT] = {"↑", "↓",  "←",  "→",  "X",  "Y",    "A",
                                                            "B", "L1", "L2", "R1", "R2", "View", "Menu"};
static const char *const k_diag_axis_names[YJC_AXIS_COUNT] = {"左X", "左Y", "右X", "右Y", "左旋钮", "右旋钮"};
static const uint32_t k_diag_rgb_colors[5] = {0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF, 0x000000};
static const char *const k_diag_rgb_names[5] = {"红", "绿", "蓝", "白", "灭"};
static const uint32_t k_diag_disp_colors[5] = {0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF, 0x000000};
static const char *const k_diag_disp_names[6] = {"红", "绿", "蓝", "白", "黑", "彩条"};

static uint8_t s_diag_state;
static uint8_t s_diag_sel;        /* 设备列表焦点 */
static uint8_t s_diag_item;       /* 当前设备 */
static uint8_t s_diag_detail_sel; /* 0 检测 1 校准 */
static lv_obj_t *s_diag_scroll;
static lv_obj_t *s_diag_rows[DIAG_DEV_COUNT];
static int16_t s_diag_row_y[DIAG_DEV_COUNT];
static lv_obj_t *s_diag_detail_rows[2];
static lv_obj_t *s_diag_val[8];
static uint8_t s_diag_kv_n;
static lv_obj_t *s_diag_key_box[YJC_KEY_COUNT];
static lv_obj_t *s_diag_key_lbl[YJC_KEY_COUNT];
static uint8_t s_diag_key_prev[YJC_KEY_COUNT];
static lv_obj_t *s_cal_raw_lbl;
static yjc_diag_i2c_t s_diag_i2c;
static bool s_diag_i2c_valid;
static esp_err_t s_diag_nvs_read_err = ESP_FAIL;
static bool s_diag_nvs_read_valid;
static esp_err_t s_diag_nvs_err = ESP_FAIL;
static bool s_diag_nvs_tested;
static esp_err_t s_diag_rf_err = ESP_FAIL;
static uint8_t s_diag_rf_status;
static uint8_t s_diag_rf_config;
static bool s_diag_rf_valid;
static uint8_t s_diag_rgb_idx;
static bool s_diag_rgb_active;
#define DIAG_TEST_PARAM_ROWS 3u
#define DIAG_ARRAY_LEN(a)    (sizeof(a) / sizeof((a)[0]))
static const uint8_t k_motor_speed_pct[] = {30u, 60u, 100u};
static const uint16_t k_motor_pulse_ms[] = {100u, 200u, 400u, 800u};
static const uint8_t k_test_count[] = {1u, 2u, 3u, 5u};
static const uint16_t k_speaker_freq_hz[] = {500u, 1000u, 2000u, 4000u};
static const uint16_t k_speaker_pulse_ms[] = {100u, 300u, 500u, 1000u};
static uint8_t s_motor_speed_idx;
static uint8_t s_motor_pulse_idx = 1u;
static uint8_t s_motor_count_idx;
static uint8_t s_motor_row_sel;
static bool s_motor_tested;
static char s_motor_last[24];
static uint8_t s_spk_freq_idx = 1u;
static uint8_t s_spk_pulse_idx = 1u;
static uint8_t s_spk_count_idx;
static uint8_t s_spk_row_sel;
static bool s_spk_tested;
static char s_spk_last[24];
static lv_obj_t *s_test_rows[DIAG_TEST_PARAM_ROWS];
static lv_obj_t *s_test_last_lbl;
static lv_obj_t *s_test_state_lbl;
static uint8_t s_diag_mpu_who;
static int16_t s_diag_mpu_accel[3];
static int16_t s_diag_mpu_off[3];
static bool s_diag_mpu_off_valid;
static esp_err_t s_diag_mpu_err = ESP_FAIL;
static bool s_diag_mpu_valid;
static uint32_t s_diag_last_ms;
static uint32_t s_diag_slow_ms;
static uint8_t s_diag_disp_color;
static uint8_t s_bat_digits[4];
static uint8_t s_bat_pos;
static uint8_t s_bat_step; /* 0 编辑 1 预览 2 已保存 */
static int32_t s_bat_pending_q16;
static char s_bat_msg[24];
static uint8_t s_diag_mpu_cal_step; /* 0 待采样 1 已采样 2 已保存 */
static esp_err_t s_diag_mpu_cal_err = ESP_OK;
static int16_t s_diag_mpu_cal_result[3];
typedef enum {
    DIAG_CAL_INTRO = 0,
    DIAG_CAL_ZERO,
    DIAG_CAL_EP1_READY,
    DIAG_CAL_EP1_SAMPLING,
    DIAG_CAL_EP2_READY,
    DIAG_CAL_EP2_SAMPLING,
    DIAG_CAL_RETRY,
    DIAG_CAL_DONE,
} diag_cal_step_t;
#define DIAG_CAL_POINT_MS 400u

static uint8_t s_cal_step;
static uint8_t s_cal_axis;
static uint8_t s_cal_first_axis;
static uint8_t s_cal_axis_count;
static int16_t s_cal_ep_first;
static char s_cal_msg[24];
static bool s_cal_saved_ok;
static yjc_input_calib_snapshot_t s_cal_backup;

static lv_obj_t *s_about_scroll;
static uint8_t s_about_hold_key = 0xFFu;

#define ABOUT_SUPPORT_EMAIL "support@example.com" /* 占位，正式邮箱发布前替换 */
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
static bool s_bl_sleeping;   /* 背光超时息屏；任意键先唤醒不触发动作 */
static bool s_bl_lit = true; /* 缓存当前背光 GPIO 状态，避免每键重复 I2C 写 */
#define FAULT_LOG_CAP  16
#define UI_HINT_MAIN_A "A 绑定  Menu 菜单  View 切换"
#define UI_HINT_MAIN   "Menu 菜单    View 主页切换"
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
static lv_obj_t *s_bind_lbl;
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
    /* 完整层级路径较长时降一档字号并收紧字距，保证不截断 */
    lv_obj_update_layout(l);
    if (lv_obj_get_width(l) > 232) {
        lv_obj_set_style_text_font(l, UI_FONT_BODY, 0);
        lv_obj_set_style_text_letter_space(l, -1, 0);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 4, 0);
    }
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
    /* 绑定状态/结果（A 页按 A 发起绑定，最多 YJC_LINK_BIND_ROUNDS 轮） */
    s_bind_lbl = text(s_main_a, "未绑定  A 绑定", UI_COLOR_TEXT2);
    lv_obj_set_width(s_bind_lbl, 240);
    lv_obj_set_style_text_align(s_bind_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(s_bind_lbl, 0, 157);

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
            lv_obj_set_hidden(s_ch_lbl[i], false);
            lv_obj_set_hidden(s_ch_bar[i], false);
        } else {
            lv_obj_set_hidden(s_ch_lbl[i], true);
            lv_obj_set_hidden(s_ch_bar[i], true);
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
    if (s_ms_tab == 3u) {
        return 6u;
    }
    return 2u;
}

static void model_settings_build(lv_obj_t *parent)
{
    const yjc_model_t *m = yjc_model_current();
    static const char *tabs[4] = {"通道", "失控", "输出", "绑定"};
    for (uint8_t i = 0; i < 4u; i++) {
        lv_obj_t *t = text(parent, tabs[i], i == s_ms_tab ? UI_COLOR_ACCENT : UI_COLOR_TEXT2);
        lv_obj_set_width(t, 54);
        lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(t, 6 + i * 58, 27);
    }
    lv_obj_t *ul = plain(parent, UI_COLOR_ACCENT, 1);
    lv_obj_set_size(ul, 28, 2);
    lv_obj_set_pos(ul, 19 + s_ms_tab * 58, 44);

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
    } else if (s_ms_tab == 2u) {
        lv_snprintf(labels[n], 40, "输出通道");
        lv_snprintf(values[n++], 24, "12");
        lv_snprintf(labels[n], 40, "输出模式");
        lv_snprintf(values[n++], 24, "待实现");
    } else {
        yjc_model_binding_t b;
        yjc_link_status_t lk;
        bool bound = yjc_model_binding_get(yjc_model_current_index(), &b);
        (void)yjc_link_status(&lk);
        static const char *bn[5] = {"空闲", "进行中", "成功", "超时", "错误"};
        lv_snprintf(labels[n], 40, "绑定状态");
        lv_snprintf(values[n++], 24, "%s", bound ? "已绑定" : "未绑定");
        lv_snprintf(labels[n], 40, "设备地址");
        if (bound) {
            lv_snprintf(values[n++], 24, "%02X %02X %02X %02X %02X", (unsigned)b.addr[0], (unsigned)b.addr[1],
                        (unsigned)b.addr[2], (unsigned)b.addr[3], (unsigned)b.addr[4]);
        } else {
            lv_snprintf(values[n++], 24, "--");
        }
        lv_snprintf(labels[n], 40, "跳频种子");
        if (bound) {
            lv_snprintf(values[n++], 24, "%08X", (unsigned)b.seed);
        } else {
            lv_snprintf(values[n++], 24, "--");
        }
        lv_snprintf(labels[n], 40, "绑定进程");
        lv_snprintf(values[n++], 24, "%s", bn[lk.bind < 5u ? lk.bind : 0u]);
        lv_snprintf(labels[n], 40, "发起绑定");
        lv_snprintf(values[n++], 24, "A 执行");
        lv_snprintf(labels[n], 40, "解除绑定");
        lv_snprintf(values[n++], 24, "%s", bound ? "A 执行" : "--");
    }
    s_l2_row_count = n;
    if (s_model_sel >= n) {
        s_model_sel = 0;
    }
    memset(s_l2_rows, 0, sizeof(s_l2_rows));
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
        s_l2_rows[i] = row;
    }
}

static const char *const k_rename_keys[MODEL_RENAME_ROWS] = {
    "ABCDEFGH", "IJKLMNOP", "QRSTUVWX", "YZ012345", "6789 _-.",
};

static void model_rename_refresh_name(void)
{
    if (s_rename_name_lbl != NULL) {
        lv_label_set_text(s_rename_name_lbl, s_model_rename_buf[0] != '\0' ? s_model_rename_buf : "_");
    }
}

static void model_rename_build(lv_obj_t *parent)
{
    memset(s_rename_cells, 0, sizeof(s_rename_cells));
    lv_obj_t *nl = text(parent, s_model_rename_buf[0] != '\0' ? s_model_rename_buf : "_", UI_COLOR_ACCENT);
    lv_obj_set_pos(nl, 12, 30);
    s_rename_name_lbl = nl;
    lv_obj_t *l1 = text(parent, "↑↓←→ 选字  A 输入", UI_COLOR_TEXT2);
    lv_obj_set_pos(l1, 12, 52);
    lv_obj_t *l2 = text(parent, "X 删除  Y 保存  B 返回", UI_COLOR_TEXT2);
    lv_obj_set_pos(l2, 12, 70);
    for (uint8_t r = 0; r < MODEL_RENAME_ROWS; r++) {
        for (uint8_t c = 0; c < MODEL_RENAME_COLS; c++) {
            const bool sel = (r == s_model_rename_row && c == s_model_rename_col);
            lv_obj_t *key = plain(parent, sel ? UI_COLOR_SEL : UI_COLOR_CARD, 4);
            lv_obj_set_size(key, 26, 24);
            lv_obj_set_pos(key, 9 + c * 28, 94 + r * 28);
            lv_obj_set_style_border_width(key, 1, 0);
            lv_obj_set_style_border_color(key, ui_color(UI_COLOR_BORDER), 0);
            char ch = k_rename_keys[r][c];
            lv_obj_t *kl = text(key, ch == ' ' ? "空" : (char[]){ch, '\0'}, UI_COLOR_TEXT);
            lv_obj_center(kl);
            s_rename_cells[r][c] = key;
        }
    }
}

static bool model_rename_key(uint8_t key_id)
{
    if (key_id == YJC_KEY_DOWN_ID || key_id == YJC_KEY_UP_ID || key_id == YJC_KEY_RIGHT_ID ||
        key_id == YJC_KEY_LEFT_ID) {
        uint8_t old_row = s_model_rename_row;
        uint8_t old_col = s_model_rename_col;
        if (key_id == YJC_KEY_DOWN_ID) {
            s_model_rename_row = (uint8_t)((s_model_rename_row + 1u) % MODEL_RENAME_ROWS);
        } else if (key_id == YJC_KEY_UP_ID) {
            s_model_rename_row = (uint8_t)((s_model_rename_row + MODEL_RENAME_ROWS - 1u) % MODEL_RENAME_ROWS);
        } else if (key_id == YJC_KEY_RIGHT_ID) {
            s_model_rename_col = (uint8_t)((s_model_rename_col + 1u) % MODEL_RENAME_COLS);
        } else {
            s_model_rename_col = (uint8_t)((s_model_rename_col + MODEL_RENAME_COLS - 1u) % MODEL_RENAME_COLS);
        }
        row_set_selected(s_rename_cells[old_row][old_col], false);
        row_set_selected(s_rename_cells[s_model_rename_row][s_model_rename_col], true);
        return true;
    }
    if (key_id == YJC_KEY_A_ID) {
        size_t len = strlen(s_model_rename_buf);
        if (len + 1u < sizeof(s_model_rename_buf)) {
            s_model_rename_buf[len] = k_rename_keys[s_model_rename_row][s_model_rename_col];
            s_model_rename_buf[len + 1u] = '\0';
            model_rename_refresh_name();
        }
        return true;
    }
    if (key_id == YJC_KEY_X_ID) {
        size_t len = strlen(s_model_rename_buf);
        while (len > 0u && ((unsigned char)s_model_rename_buf[len - 1u] & 0xC0u) == 0x80u) {
            len--;
        }
        if (len > 0u) {
            s_model_rename_buf[len - 1u] = '\0';
            model_rename_refresh_name();
        }
        return true;
    }
    if (key_id == YJC_KEY_Y_ID) {
        /* Y 只保存、不返回；B 只返回、不保存 */
        if (s_model_rename_buf[0] != '\0') {
            yjc_model_t *m = yjc_model_edit(s_model_sel);
            if (m != NULL) {
                lv_snprintf(m->name, sizeof(m->name), "%s", s_model_rename_buf);
                if (yjc_model_save() == ESP_OK) {
                    log_add("操作: 模型重命名");
                }
            }
        }
        return true;
    }
    if (key_id == YJC_KEY_B_ID) {
        s_model_view = 1;
        model_page_build();
        return true;
    }
    return true;
}

static void model_page_build(void)
{
    memset(s_l2_rows, 0, sizeof(s_l2_rows));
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
    } else if (s_model_view == 4) {
        navbar(s_level2, "/ 模型列表 / 重命名");
        model_rename_build(s_level2);
        return;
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
    bool cur_bound = (s_model_view == 0) && yjc_model_binding_get(yjc_model_current_index(), NULL);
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
        if (s_model_view == 0 && i == 0) {
            lv_obj_t *v = text(row, cur_bound ? "已绑定" : "未绑定", UI_COLOR_TEXT2);
            lv_obj_align(v, LV_ALIGN_RIGHT_MID, -8, 0);
        } else {
            lv_obj_t *arrow = text(row, ">", UI_COLOR_TEXT2);
            lv_obj_align(arrow, LV_ALIGN_RIGHT_MID, -8, 0);
        }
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
        {"", "", "", ""},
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
        s_ms_tab = (uint8_t)((s_ms_tab + (key_id == YJC_KEY_RIGHT_ID ? 1u : 3u)) % 4u);
        s_model_sel = 0;
        model_page_build();
        return true;
    }
    if (key_id == YJC_KEY_UP_ID || key_id == YJC_KEY_DOWN_ID) {
        if (rows > 0u) {
            uint8_t old_sel = s_model_sel;
            if (key_id == YJC_KEY_DOWN_ID) {
                s_model_sel = (uint8_t)((s_model_sel + 1u) % rows);
            } else {
                s_model_sel = (uint8_t)((s_model_sel + rows - 1u) % rows);
            }
            model_rows_set_sel(old_sel, s_model_sel);
        }
        return true;
    }
    if (key_id == YJC_KEY_A_ID) {
        if (s_ms_tab == 3u) {
            if (s_model_sel == 4u) {
                if (yjc_link_bind_start() == ESP_OK) {
                    log_add("操作: 发起绑定");
                }
            } else if (s_model_sel == 5u) {
                if (yjc_model_binding_clear(yjc_model_current_index()) == ESP_OK) {
                    log_add("操作: 解除绑定");
                }
            }
            model_page_build();
        } else if ((s_ms_tab == 0u || s_ms_tab == 1u) && rows > 0u) {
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

static void model_rows_set_sel(uint8_t old_sel, uint8_t new_sel)
{
    if (old_sel < 8u) {
        row_set_selected(s_l2_rows[old_sel], false);
        if (s_model_view == 3u) {
            row_set_value_color(s_l2_rows[old_sel], UI_COLOR_TEXT2);
        }
    }
    if (new_sel < 8u) {
        row_set_selected(s_l2_rows[new_sel], true);
        if (s_model_view == 3u) {
            row_set_value_color(s_l2_rows[new_sel], s_ms_edit ? UI_COLOR_ACCENT : UI_COLOR_TEXT2);
        }
    }
}

/* 模型管理页按键；返回 true 表示已处理 */
static bool model_page_key(uint8_t key_id)
{
    if (s_model_view == 4u) {
        return model_rename_key(key_id);
    }
    if (s_model_view == 3u) {
        return model_settings_key(key_id);
    }
    if (key_id == YJC_KEY_DOWN_ID || key_id == YJC_KEY_UP_ID) {
        if (s_l2_row_count > 0u) {
            uint8_t old_sel = s_model_sel;
            if (key_id == YJC_KEY_DOWN_ID) {
                s_model_sel = (uint8_t)((s_model_sel + 1u) % s_l2_row_count);
            } else {
                s_model_sel = (uint8_t)((s_model_sel + s_l2_row_count - 1u) % s_l2_row_count);
            }
            model_rows_set_sel(old_sel, s_model_sel);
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
            const yjc_model_t *m = yjc_model_at(s_model_sel);
            if (m != NULL) {
                lv_snprintf(s_model_rename_buf, sizeof(s_model_rename_buf), "%s", m->name);
                s_model_rename_row = 0;
                s_model_rename_col = 0;
                s_model_view = 4;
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

static void row_set_selected(lv_obj_t *row, bool sel)
{
    if (row != NULL) {
        lv_obj_set_style_bg_color(row, ui_color(sel ? UI_COLOR_SEL : UI_COLOR_CARD), 0);
    }
}

static void row_set_value(lv_obj_t *row, const char *value)
{
    if (row != NULL && lv_obj_get_child_count(row) > 1u) {
        lv_label_set_text(lv_obj_get_child(row, 1), value);
    }
}

static void row_set_value_color(lv_obj_t *row, uint32_t color)
{
    if (row != NULL && lv_obj_get_child_count(row) > 1u) {
        lv_obj_set_style_text_color(lv_obj_get_child(row, 1), ui_color(color), 0);
    }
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

static void log_clear(void)
{
    s_log_n = 0u;
}

static void log_add(const char *what)
{
    uint32_t sec = (uint32_t)(esp_timer_get_time() / 1000000);
    uint8_t slot = (uint8_t)(s_log_n % FAULT_LOG_CAP);
    lv_snprintf(s_log[slot], sizeof(s_log[slot]), "%02u:%02u %s", (unsigned)((sec / 60u) % 100u), (unsigned)(sec % 60u),
                what);
    s_log_n++;
}

static lv_obj_t *diag_value_label(lv_obj_t *parent, int y, const char *label)
{
    lv_obj_t *row = plain(parent, UI_COLOR_CARD, UI_RADIUS_ROW);
    lv_obj_set_size(row, 216, 26);
    lv_obj_set_pos(row, 12, y);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_border_color(row, ui_color(UI_COLOR_BORDER), 0);
    lv_obj_t *rl = text(row, label, UI_COLOR_TEXT);
    lv_obj_align(rl, LV_ALIGN_LEFT_MID, 8, 0);
    lv_obj_t *vl = text(row, "--", UI_COLOR_TEXT2);
    lv_obj_align(vl, LV_ALIGN_RIGHT_MID, -8, 0);
    return vl;
}

static void fmt_scale(char *buf, size_t n, int32_t q16)
{
    int32_t ip = q16 / 65536;
    int32_t frac = (int32_t)(((int64_t)(q16 % 65536) * 10000 + 32768) / 65536);
    lv_snprintf(buf, n, "%d.%04d", (int)ip, (int)frac);
}

static const char *charge_name(yjc_charge_state_t c)
{
    switch (c) {
    case YJC_CHARGE_SLOW:
        return "慢充";
    case YJC_CHARGE_FAST:
        return "快充";
    case YJC_CHARGE_FULL:
        return "充满";
    case YJC_CHARGE_FAULT:
        return "故障";
    default:
        return "无";
    }
}

static const char *switch_name(int8_t v)
{
    return v < 0 ? "下" : (v > 0 ? "上" : "中");
}

static const char *bit_level(uint8_t raw, uint8_t bit)
{
    return (raw & (1u << bit)) ? "高" : "低";
}

static void about_group(lv_obj_t *parent, int y, const char *title)
{
    lv_obj_t *l = text(parent, title, UI_COLOR_TEXT2);
    lv_obj_set_pos(l, 12, y);
}

static lv_obj_t *about_row(lv_obj_t *parent, int y, const char *label, const char *value, bool sel)
{
    return page_row_sized(parent, y, label, value, sel, 24);
}

static void about_page_build(void)
{
    s_about_hold_key = 0xFFu;
    s_about_scroll = lv_obj_create(s_level2);
    lv_obj_remove_style_all(s_about_scroll);
    lv_obj_set_size(s_about_scroll, 240, 276);
    lv_obj_set_pos(s_about_scroll, 0, 24);
    lv_obj_set_style_bg_opa(s_about_scroll, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(s_about_scroll, 0, 0);
    lv_obj_set_scroll_dir(s_about_scroll, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_about_scroll, LV_SCROLLBAR_MODE_OFF);

    esp_chip_info_t chip = {0};
    esp_chip_info(&chip);
    const esp_app_desc_t *desc = esp_app_get_description();
    char dev_id[40];
    lv_snprintf(dev_id, sizeof(dev_id), "ESP32-S3 %u核 rev%d", (unsigned)chip.cores, (int)chip.revision);
    char ui_ver[24];
    lv_snprintf(ui_ver, sizeof(ui_ver), "LVGL %d.%d", LVGL_VERSION_MAJOR, LVGL_VERSION_MINOR);
    char fw_ver[24];
    lv_snprintf(fw_ver, sizeof(fw_ver), "v%s", desc != NULL ? desc->version : "unknown");
    char proto_ver[16];
    lv_snprintf(proto_ver, sizeof(proto_ver), "v%u", (unsigned)YJ_PROTOCOL_VERSION);

    int y = 4;
    about_group(s_about_scroll, y, "产品");
    y += 16;
    about_row(s_about_scroll, y, "产品名", "YUJ 驭界遥控终端", false);
    y += 26;
    about_row(s_about_scroll, y, "型号代码", "YJC-01", false);
    y += 26;
    about_row(s_about_scroll, y, "设备标识", dev_id, false);
    y += 26 + 4;

    about_group(s_about_scroll, y, "固件");
    y += 16;
    about_row(s_about_scroll, y, "系统固件", fw_ver, false);
    y += 26;
    about_row(s_about_scroll, y, "构建编号", YJC_BUILD_STAMP, false);
    y += 26;
    about_row(s_about_scroll, y, "协议版本", proto_ver, false);
    y += 26;
    about_row(s_about_scroll, y, "UI 组件", ui_ver, false);
    y += 26 + 4;

    about_group(s_about_scroll, y, "硬件");
    y += 16;
    about_row(s_about_scroll, y, "屏幕", "2.4\" TFT LCD 240×320", false);
    y += 26 + 4;

    about_group(s_about_scroll, y, "服务支持");
    y += 16;
    about_row(s_about_scroll, y, "邮箱", ABOUT_SUPPORT_EMAIL, false);
    y += 26;
    lv_obj_t *qr = lv_image_create(s_about_scroll);
    lv_image_set_src(qr, &ic_about_qr);
    lv_obj_set_pos(qr, (240 - 112) / 2, y + 4);
    y += 4 + 112 + 4;
    lv_obj_t *cap = text(s_about_scroll, "扫码联系我们", UI_COLOR_TEXT2);
    lv_obj_set_width(cap, 240);
    lv_obj_set_style_text_align(cap, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(cap, 0, y);
    y += 22;
    /* 底部留白：滚到底时二维码与说明不被提示条遮挡 */
    lv_obj_t *pad = plain(s_about_scroll, UI_COLOR_BG, 0);
    lv_obj_set_size(pad, 240, 24);
    lv_obj_set_pos(pad, 0, y);
    lv_obj_set_scrollable(pad, false);
}

typedef struct {
    char label[24];
    char value[40];
} diag_kv_t;

static void diag_kv_set(diag_kv_t *kv, uint8_t *n, uint8_t max, const char *label, const char *value)
{
    if (*n >= max) {
        return;
    }
    lv_snprintf(kv[*n].label, sizeof(kv[*n].label), "%s", label);
    lv_snprintf(kv[*n].value, sizeof(kv[*n].value), "%s", value);
    (*n)++;
}

static void diag_probe_all(void)
{
    s_diag_i2c_valid = (yjc_diag_i2c_probe(&s_diag_i2c) == ESP_OK);
    s_diag_nvs_read_err = yjc_diag_nvs_read_check();
    s_diag_nvs_read_valid = true;
    s_diag_rf_err = yjc_diag_radio_probe(&s_diag_rf_status, &s_diag_rf_config);
    s_diag_rf_valid = true;
    (void)yjc_diag_mpu_cal_load(s_diag_mpu_off, &s_diag_mpu_off_valid);
}

static void diag_mpu_refresh(void)
{
    int16_t acc[3] = {0};
    uint8_t who = 0;
    s_diag_mpu_err = yjc_diag_mpu_read(&who, acc);
    s_diag_mpu_who = who;
    for (int i = 0; i < 3; i++) {
        s_diag_mpu_accel[i] = acc[i];
    }
    s_diag_mpu_valid = (s_diag_mpu_err == ESP_OK);
    (void)yjc_diag_mpu_cal_load(s_diag_mpu_off, &s_diag_mpu_off_valid);
}

static void diag_slow_refresh(uint8_t item)
{
    if (item == DIAG_DEV_MPU) {
        diag_mpu_refresh();
    } else if (item == DIAG_DEV_TCA || item == DIAG_DEV_ADS) {
        s_diag_i2c_valid = (yjc_diag_i2c_probe(&s_diag_i2c) == ESP_OK);
    } else if (item == DIAG_DEV_NVS) {
        s_diag_nvs_read_err = yjc_diag_nvs_read_check();
        s_diag_nvs_read_valid = true;
    } else if (item == DIAG_DEV_RF) {
        s_diag_rf_err = yjc_diag_radio_probe(&s_diag_rf_status, &s_diag_rf_config);
        s_diag_rf_valid = true;
    }
}

static diag_status_t diag_device_status(uint8_t dev)
{
    yjc_input_snapshot_t in;
    yjc_power_snapshot_t pw;
    switch (dev) {
    case DIAG_DEV_STICKS:
    case DIAG_DEV_KNOBS:
    case DIAG_DEV_SWITCHES:
    case DIAG_DEV_KEYS:
        return (yjc_input_snapshot(&in) && yjc_input_healthy()) ? DIAG_ST_NORMAL : DIAG_ST_ABNORMAL;
    case DIAG_DEV_DISPLAY:
    case DIAG_DEV_RGB:
    case DIAG_DEV_SPEAKER:
    case DIAG_DEV_MOTOR:
        return DIAG_ST_UNKNOWN; /* 执行器无回执，需人工测试 */
    case DIAG_DEV_MPU:
        return s_diag_i2c.mpu6050_ack ? DIAG_ST_NORMAL : DIAG_ST_ABNORMAL;
    case DIAG_DEV_BATTERY:
    case DIAG_DEV_CHARGE:
        return yjc_power_snapshot(&pw) ? DIAG_ST_NORMAL : DIAG_ST_ABNORMAL;
    case DIAG_DEV_NVS:
        return !s_diag_nvs_read_valid ? DIAG_ST_UNKNOWN
                                      : (s_diag_nvs_read_err == ESP_OK ? DIAG_ST_NORMAL : DIAG_ST_ABNORMAL);
    case DIAG_DEV_TCA:
        return (s_diag_i2c.i2c1_ok && s_diag_i2c.tca1_ack && s_diag_i2c.tca2_ack) ? DIAG_ST_NORMAL : DIAG_ST_ABNORMAL;
    case DIAG_DEV_ADS:
        return (s_diag_i2c.i2c0_ok && s_diag_i2c.ads7828_ack) ? DIAG_ST_NORMAL : DIAG_ST_ABNORMAL;
    case DIAG_DEV_RF:
        return !s_diag_rf_valid ? DIAG_ST_UNKNOWN : (s_diag_rf_err == ESP_OK ? DIAG_ST_NORMAL : DIAG_ST_ABNORMAL);
    default:
        return DIAG_ST_UNKNOWN;
    }
}

static const char *diag_status_str(diag_status_t st)
{
    switch (st) {
    case DIAG_ST_NORMAL:
        return "正常";
    case DIAG_ST_ABNORMAL:
        return "异常";
    default:
        return "未检测";
    }
}

static uint32_t diag_status_color(diag_status_t st)
{
    if (st == DIAG_ST_ABNORMAL) {
        return UI_COLOR_RED;
    }
    if (st == DIAG_ST_NORMAL) {
        return UI_COLOR_GREEN;
    }
    return UI_COLOR_TEXT2;
}

static void diag_cal_status(uint8_t dev, char *buf, size_t n)
{
    switch (dev) {
    case DIAG_DEV_STICKS:
    case DIAG_DEV_KNOBS:
        lv_snprintf(buf, n, "%s", yjc_input_calib_is_saved() ? "已校准" : "未校准");
        break;
    case DIAG_DEV_MPU: {
        int16_t off[3];
        bool valid = false;
        (void)yjc_diag_mpu_cal_load(off, &valid);
        lv_snprintf(buf, n, "%s", valid ? "已校准" : "未校准");
        break;
    }
    case DIAG_DEV_BATTERY:
        lv_snprintf(buf, n, "%s", yjc_power_bat_cal_is_saved() ? "已校准" : "默认系数");
        break;
    default:
        lv_snprintf(buf, n, "—");
        break;
    }
}

static uint8_t diag_collect_check(uint8_t dev, diag_kv_t *kv, uint8_t max)
{
    uint8_t n = 0;
    char b[40];
    yjc_input_snapshot_t in = {0};
    yjc_power_snapshot_t pw = {0};
    bool in_ok = yjc_input_snapshot(&in);
    bool pw_ok = yjc_power_snapshot(&pw);
    diag_status_t st_enum = diag_device_status(dev);
    const char *st = diag_status_str(st_enum);

    switch (dev) {
    case DIAG_DEV_STICKS: {
        uint16_t raw[YJC_AXIS_COUNT] = {0};
        yjc_input_get_raw_axes(raw);
        for (uint8_t i = 0; i < 4; i++) {
            if (in_ok) {
                lv_snprintf(b, sizeof(b), "%+d/%u", in.axes[i], (unsigned)raw[i]);
            } else {
                lv_snprintf(b, sizeof(b), "--");
            }
            diag_kv_set(kv, &n, max, k_diag_axis_names[i], b);
        }
        diag_kv_set(kv, &n, max, "状态", st);
        break;
    }
    case DIAG_DEV_KNOBS: {
        uint16_t raw[YJC_AXIS_COUNT] = {0};
        yjc_input_get_raw_axes(raw);
        for (uint8_t i = 0; i < 2; i++) {
            uint8_t ax = (uint8_t)(YJC_AXIS_KNOB_L + i);
            if (in_ok) {
                lv_snprintf(b, sizeof(b), "%d/%u", in.axes[ax], (unsigned)raw[ax]);
            } else {
                lv_snprintf(b, sizeof(b), "--");
            }
            diag_kv_set(kv, &n, max, k_diag_axis_names[ax], b);
        }
        diag_kv_set(kv, &n, max, "状态", st);
        break;
    }
    case DIAG_DEV_SWITCHES:
        for (uint8_t i = 0; i < YJC_SWITCH_COUNT; i++) {
            lv_snprintf(b, sizeof(b), "%s", in_ok ? switch_name(in.switches[i]) : "--");
            char lb[16];
            lv_snprintf(lb, sizeof(lb), "拨杆 %u", (unsigned)(i + 1u));
            diag_kv_set(kv, &n, max, lb, b);
        }
        diag_kv_set(kv, &n, max, "状态", st);
        break;
    case DIAG_DEV_RGB: {
        static const char *bri[YJC_LED_BRI_COUNT] = {"低", "中", "高"};
        diag_kv_set(kv, &n, max, "测试色", s_diag_rgb_active ? k_diag_rgb_names[s_diag_rgb_idx] : "无");
        diag_kv_set(kv, &n, max, "亮度", bri[s_led_bri < YJC_LED_BRI_COUNT ? s_led_bri : YJC_LED_BRI_MID]);
        diag_kv_set(kv, &n, max, "状态", s_diag_rgb_active ? "测试中" : "未检测");
        break;
    }
    case DIAG_DEV_SPEAKER:
    case DIAG_DEV_MOTOR:
        /* 参数化测试页由 diag_test_build 单独绘制 */
        break;
    case DIAG_DEV_MPU: {
        lv_snprintf(b, sizeof(b), "0x%02X", s_diag_mpu_who);
        diag_kv_set(kv, &n, max, "WHO_AM_I", b);
        static const char *an[3] = {"ACC X", "ACC Y", "ACC Z"};
        for (int i = 0; i < 3; i++) {
            int v = s_diag_mpu_accel[i] - (s_diag_mpu_off_valid ? s_diag_mpu_off[i] : 0);
            lv_snprintf(b, sizeof(b), "%d", v);
            diag_kv_set(kv, &n, max, an[i], b);
        }
        diag_kv_set(kv, &n, max, "零偏", s_diag_mpu_off_valid ? "已校准" : "未校准");
        diag_kv_set(kv, &n, max, "状态", s_diag_mpu_valid ? "正常" : "异常");
        break;
    }
    case DIAG_DEV_BATTERY:
        if (pw_ok) {
            lv_snprintf(b, sizeof(b), "%u mV", (unsigned)pw.mv);
        } else {
            lv_snprintf(b, sizeof(b), "--");
        }
        diag_kv_set(kv, &n, max, "电压", b);
        if (pw_ok) {
            lv_snprintf(b, sizeof(b), "%u%%", (unsigned)pw.level);
        } else {
            lv_snprintf(b, sizeof(b), "--");
        }
        diag_kv_set(kv, &n, max, "电量", b);
        fmt_scale(b, sizeof(b), yjc_power_bat_cal_get());
        diag_kv_set(kv, &n, max, "标定系数", b);
        diag_kv_set(kv, &n, max, "校准状态", yjc_power_bat_cal_is_saved() ? "已校准" : "默认系数");
        diag_kv_set(kv, &n, max, "状态", pw_ok ? (pw.critical ? "严重低电" : (pw.low ? "低电" : "正常")) : "异常");
        break;
    case DIAG_DEV_CHARGE:
        diag_kv_set(kv, &n, max, "状态", pw_ok ? charge_name(pw.charge) : "异常");
        lv_snprintf(b, sizeof(b), "0x%02X", pw_ok ? pw.raw_status : 0u);
        diag_kv_set(kv, &n, max, "原始 P1", b);
        if (pw_ok) {
            diag_kv_set(kv, &n, max, "CHRG", bit_level(pw.raw_status, BOARD_TCA2_P1_TP5100_CHRG));
            diag_kv_set(kv, &n, max, "IP LED", bit_level(pw.raw_status, BOARD_TCA2_P1_IP2326_LED));
            diag_kv_set(kv, &n, max, "PG", bit_level(pw.raw_status, BOARD_TCA2_P1_CH224_PG));
        }
        diag_kv_set(kv, &n, max, "检测", pw_ok ? "正常" : "异常");
        break;
    case DIAG_DEV_NVS:
        diag_kv_set(kv, &n, max, "只读检查",
                    !s_diag_nvs_read_valid ? "未检测" : (s_diag_nvs_read_err == ESP_OK ? "PASS" : "FAIL"));
        diag_kv_set(kv, &n, max, "读写测试",
                    !s_diag_nvs_tested ? "未测试" : (s_diag_nvs_err == ESP_OK ? "PASS" : "FAIL"));
        diag_kv_set(kv, &n, max, "范围", "仅 selftest 命名空间");
        break;
    case DIAG_DEV_TCA:
        diag_kv_set(kv, &n, max, "0x20 TCA1", s_diag_i2c_valid ? (s_diag_i2c.tca1_ack ? "ACK" : "NO ACK") : "未检测");
        diag_kv_set(kv, &n, max, "0x21 TCA2", s_diag_i2c_valid ? (s_diag_i2c.tca2_ack ? "ACK" : "NO ACK") : "未检测");
        diag_kv_set(kv, &n, max, "总线 I2C1", s_diag_i2c.i2c1_ok ? "正常" : "异常");
        break;
    case DIAG_DEV_ADS: {
        uint16_t raw[YJC_AXIS_COUNT] = {0};
        yjc_input_get_raw_axes(raw);
        diag_kv_set(kv, &n, max, "0x48 ADS7828",
                    s_diag_i2c_valid ? (s_diag_i2c.ads7828_ack ? "ACK" : "NO ACK") : "未检测");
        diag_kv_set(kv, &n, max, "总线 I2C0", s_diag_i2c.i2c0_ok ? "正常" : "异常");
        for (uint8_t i = 0; i < YJC_AXIS_COUNT; i++) {
            char lb[24];
            lv_snprintf(lb, sizeof(lb), "%s 原码", k_diag_axis_names[i]);
            lv_snprintf(b, sizeof(b), "%u", (unsigned)raw[i]);
            diag_kv_set(kv, &n, max, lb, b);
        }
        break;
    }
    case DIAG_DEV_RF: {
        yjc_link_status_t lk = {0};
        (void)yjc_link_status(&lk);
        lv_snprintf(b, sizeof(b), "0x%02X", s_diag_rf_status);
        diag_kv_set(kv, &n, max, "STATUS", b);
        lv_snprintf(b, sizeof(b), "0x%02X", s_diag_rf_config);
        diag_kv_set(kv, &n, max, "CONFIG", b);
        diag_kv_set(kv, &n, max, "SPI", s_diag_rf_err == ESP_OK ? "正常" : "异常");
        diag_kv_set(kv, &n, max, "链路", lk.up ? "在线" : "搜索");
        diag_kv_set(kv, &n, max, "检测", st);
        break;
    }
    default:
        break;
    }
    return n;
}

static lv_obj_t *diag_list_row(lv_obj_t *parent, int y, const char *label, diag_status_t st, bool sel)
{
    lv_obj_t *row = plain(parent, sel ? UI_COLOR_SEL : UI_COLOR_CARD, UI_RADIUS_ROW);
    lv_obj_set_size(row, 216, 24);
    lv_obj_set_pos(row, 12, y);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_border_color(row, ui_color(UI_COLOR_BORDER), 0);
    lv_obj_t *rl = text(row, label, UI_COLOR_TEXT);
    lv_obj_align(rl, LV_ALIGN_LEFT_MID, 8, 0);
    lv_obj_t *vl = text(row, diag_status_str(st), diag_status_color(st));
    lv_obj_align(vl, LV_ALIGN_RIGHT_MID, -22, 0);
    lv_obj_t *ar = text(row, ">", UI_COLOR_TEXT2);
    lv_obj_align(ar, LV_ALIGN_RIGHT_MID, -8, 0);
    return row;
}

static void diag_list_ensure_visible(uint8_t dev)
{
    if (s_diag_scroll == NULL || dev >= DIAG_DEV_COUNT || s_diag_rows[dev] == NULL) {
        return;
    }
    int32_t top = s_diag_row_y[dev];
    int32_t bottom = top + lv_obj_get_height(s_diag_rows[dev]);
    int32_t sy = lv_obj_get_scroll_y(s_diag_scroll);
    int32_t vh = lv_obj_get_height(s_diag_scroll);
    int32_t target = sy;
    if (top < sy) {
        target = top;
    } else if (bottom > sy + vh) {
        target = bottom - vh;
    }
    if (target != sy) {
        lv_obj_scroll_to_y(s_diag_scroll, target, LV_ANIM_OFF);
    }
}

static void diag_row_set_sel(lv_obj_t *row, bool sel)
{
    row_set_selected(row, sel);
}

static void diag_list_set_sel(uint8_t old_dev, uint8_t new_dev)
{
    if (old_dev < DIAG_DEV_COUNT) {
        diag_row_set_sel(s_diag_rows[old_dev], false);
    }
    if (new_dev < DIAG_DEV_COUNT) {
        diag_row_set_sel(s_diag_rows[new_dev], true);
    }
    diag_list_ensure_visible(new_dev);
}

static void diag_list_build(void)
{
    memset(s_diag_rows, 0, sizeof(s_diag_rows));
    memset(s_diag_row_y, 0, sizeof(s_diag_row_y));
    s_diag_scroll = lv_obj_create(s_level2);
    lv_obj_remove_style_all(s_diag_scroll);
    lv_obj_set_size(s_diag_scroll, 240, 276);
    lv_obj_set_pos(s_diag_scroll, 0, UI_NAVBAR_H);
    lv_obj_set_style_bg_opa(s_diag_scroll, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(s_diag_scroll, 0, 0);
    lv_obj_set_scroll_dir(s_diag_scroll, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_diag_scroll, LV_SCROLLBAR_MODE_OFF);

    int y = 4;
    for (uint8_t g = 0; g < DIAG_GROUP_COUNT; g++) {
        lv_obj_t *gl = text(s_diag_scroll, k_diag_group_names[g], UI_COLOR_TEXT2);
        lv_obj_set_pos(gl, 12, y);
        y += 18;
        for (uint8_t dev = 0; dev < DIAG_DEV_COUNT; dev++) {
            if (k_diag_devs[dev].group != g) {
                continue;
            }
            lv_obj_t *row =
                diag_list_row(s_diag_scroll, y, k_diag_devs[dev].label, diag_device_status(dev), dev == s_diag_sel);
            s_diag_rows[dev] = row;
            s_diag_row_y[dev] = (int16_t)y;
            y += 26;
        }
        y += 6;
    }
    lv_obj_update_layout(s_diag_scroll);
    diag_list_ensure_visible(s_diag_sel);
}

static void diag_detail_set_sel(uint8_t old_sel, uint8_t new_sel)
{
    if (old_sel < 2u) {
        diag_row_set_sel(s_diag_detail_rows[old_sel], false);
    }
    if (new_sel < 2u) {
        diag_row_set_sel(s_diag_detail_rows[new_sel], true);
    }
}

static void diag_detail_build(void)
{
    char st[16];
    char cal[16];
    diag_status_t ds = diag_device_status(s_diag_item);
    lv_snprintf(st, sizeof(st), "%s", diag_status_str(ds));
    diag_cal_status(s_diag_item, cal, sizeof(cal));

    lv_obj_t *h1 = text(s_level2, "设备状态", UI_COLOR_TEXT2);
    lv_obj_set_pos(h1, 12, 28);
    lv_obj_t *v1 = diag_value_label(s_level2, 46, "检测状态");
    lv_label_set_text(v1, st);
    lv_obj_set_style_text_color(v1, ui_color(diag_status_color(ds)), 0);
    lv_obj_t *v2 = diag_value_label(s_level2, 76, "校准状态");
    lv_label_set_text(v2, cal);

    lv_obj_t *h2 = text(s_level2, "操作", UI_COLOR_TEXT2);
    lv_obj_set_pos(h2, 12, 110);
    s_diag_detail_rows[0] = page_row_sized(s_level2, 128, "检测", ">", s_diag_detail_sel == 0u, 28);
    s_diag_detail_rows[1] = NULL;
    if (k_diag_devs[s_diag_item].calibratable) {
        s_diag_detail_rows[1] = page_row_sized(s_level2, 160, "校准", ">", s_diag_detail_sel == 1u, 28);
    }
}

static uint8_t diag_cycle(uint8_t idx, uint8_t count, int dir)
{
    return (uint8_t)((idx + (uint8_t)count + (uint8_t)dir) % count);
}

static void diag_test_rows_clear(void)
{
    memset(s_test_rows, 0, sizeof(s_test_rows));
    s_test_last_lbl = NULL;
    s_test_state_lbl = NULL;
}

static void diag_test_params_build(const char *l0, const char *v0, const char *l1, const char *v1, const char *l2,
                                   const char *v2, uint8_t sel, const char *last, bool tested)
{
    diag_test_rows_clear();
    s_test_rows[0] = page_row_at(s_level2, 30, l0, v0, sel == 0u);
    s_test_rows[1] = page_row_at(s_level2, 64, l1, v1, sel == 1u);
    s_test_rows[2] = page_row_at(s_level2, 98, l2, v2, sel == 2u);
    s_test_last_lbl = diag_value_label(s_level2, 142, "最近");
    lv_label_set_text(s_test_last_lbl, last[0] != '\0' ? last : "无");
    s_test_state_lbl = diag_value_label(s_level2, 172, "状态");
    lv_label_set_text(s_test_state_lbl, tested ? "已检测" : "未检测");
    lv_obj_set_style_text_color(s_test_state_lbl, ui_color(tested ? UI_COLOR_GREEN : UI_COLOR_TEXT2), 0);
}

static void diag_motor_test_build(void)
{
    char speed[8];
    char pulse[12];
    char count[8];
    lv_snprintf(speed, sizeof(speed), "%u%%", (unsigned)k_motor_speed_pct[s_motor_speed_idx]);
    lv_snprintf(pulse, sizeof(pulse), "%ums", (unsigned)k_motor_pulse_ms[s_motor_pulse_idx]);
    lv_snprintf(count, sizeof(count), "%u", (unsigned)k_test_count[s_motor_count_idx]);
    diag_test_params_build("速度", speed, "脉冲", pulse, "次数", count, s_motor_row_sel, s_motor_last, s_motor_tested);
}

static void diag_speaker_test_build(void)
{
    char freq[12];
    char pulse[12];
    char count[8];
    lv_snprintf(freq, sizeof(freq), "%uHz", (unsigned)k_speaker_freq_hz[s_spk_freq_idx]);
    lv_snprintf(pulse, sizeof(pulse), "%ums", (unsigned)k_speaker_pulse_ms[s_spk_pulse_idx]);
    lv_snprintf(count, sizeof(count), "%u", (unsigned)k_test_count[s_spk_count_idx]);
    diag_test_params_build("频率", freq, "脉冲", pulse, "次数", count, s_spk_row_sel, s_spk_last, s_spk_tested);
}

static void diag_test_refresh(bool motor)
{
    if (s_test_rows[0] == NULL) {
        return;
    }
    char v0[12];
    char v1[12];
    char v2[8];
    if (motor) {
        lv_snprintf(v0, sizeof(v0), "%u%%", (unsigned)k_motor_speed_pct[s_motor_speed_idx]);
        lv_snprintf(v1, sizeof(v1), "%ums", (unsigned)k_motor_pulse_ms[s_motor_pulse_idx]);
        lv_snprintf(v2, sizeof(v2), "%u", (unsigned)k_test_count[s_motor_count_idx]);
    } else {
        lv_snprintf(v0, sizeof(v0), "%uHz", (unsigned)k_speaker_freq_hz[s_spk_freq_idx]);
        lv_snprintf(v1, sizeof(v1), "%ums", (unsigned)k_speaker_pulse_ms[s_spk_pulse_idx]);
        lv_snprintf(v2, sizeof(v2), "%u", (unsigned)k_test_count[s_spk_count_idx]);
    }
    row_set_value(s_test_rows[0], v0);
    row_set_value(s_test_rows[1], v1);
    row_set_value(s_test_rows[2], v2);
}

static bool diag_test_key(uint8_t key_id)
{
    const bool motor = (s_diag_item == DIAG_DEV_MOTOR);
    uint8_t *sel = motor ? &s_motor_row_sel : &s_spk_row_sel;
    if (key_id == YJC_KEY_UP_ID || key_id == YJC_KEY_DOWN_ID) {
        uint8_t old_sel = *sel;
        *sel = diag_cycle(old_sel, DIAG_TEST_PARAM_ROWS, key_id == YJC_KEY_DOWN_ID ? 1 : -1);
        row_set_selected(s_test_rows[old_sel], false);
        row_set_selected(s_test_rows[*sel], true);
        return true;
    }
    if (key_id == YJC_KEY_LEFT_ID || key_id == YJC_KEY_RIGHT_ID) {
        int dir = (key_id == YJC_KEY_RIGHT_ID) ? 1 : -1;
        if (motor) {
            if (*sel == 0u) {
                s_motor_speed_idx = diag_cycle(s_motor_speed_idx, DIAG_ARRAY_LEN(k_motor_speed_pct), dir);
            } else if (*sel == 1u) {
                s_motor_pulse_idx = diag_cycle(s_motor_pulse_idx, DIAG_ARRAY_LEN(k_motor_pulse_ms), dir);
            } else {
                s_motor_count_idx = diag_cycle(s_motor_count_idx, DIAG_ARRAY_LEN(k_test_count), dir);
            }
        } else {
            if (*sel == 0u) {
                s_spk_freq_idx = diag_cycle(s_spk_freq_idx, DIAG_ARRAY_LEN(k_speaker_freq_hz), dir);
            } else if (*sel == 1u) {
                s_spk_pulse_idx = diag_cycle(s_spk_pulse_idx, DIAG_ARRAY_LEN(k_speaker_pulse_ms), dir);
            } else {
                s_spk_count_idx = diag_cycle(s_spk_count_idx, DIAG_ARRAY_LEN(k_test_count), dir);
            }
        }
        diag_test_refresh(motor);
        return true;
    }
    if (key_id == YJC_KEY_A_ID) {
        esp_err_t err;
        if (motor) {
            uint8_t pct = k_motor_speed_pct[s_motor_speed_idx];
            uint16_t pulse = k_motor_pulse_ms[s_motor_pulse_idx];
            uint8_t count = k_test_count[s_motor_count_idx];
            err = yjc_feedback_test_motor(pct, pulse, count);
            if (err == ESP_OK) {
                s_motor_tested = true;
                lv_snprintf(s_motor_last, sizeof(s_motor_last), "%u%% %ums x%u", (unsigned)pct, (unsigned)pulse,
                            (unsigned)count);
            }
        } else {
            uint16_t freq = k_speaker_freq_hz[s_spk_freq_idx];
            uint16_t pulse = k_speaker_pulse_ms[s_spk_pulse_idx];
            uint8_t count = k_test_count[s_spk_count_idx];
            err = yjc_feedback_test_tone(freq, pulse, count);
            if (err == ESP_OK) {
                s_spk_tested = true;
                lv_snprintf(s_spk_last, sizeof(s_spk_last), "%uHz %ums x%u", (unsigned)freq, (unsigned)pulse,
                            (unsigned)count);
            }
        }
        const char *last = motor ? s_motor_last : s_spk_last;
        const bool tested = motor ? s_motor_tested : s_spk_tested;
        if (s_test_last_lbl != NULL) {
            lv_label_set_text(s_test_last_lbl, last[0] != '\0' ? last : "无");
        }
        if (s_test_state_lbl != NULL) {
            lv_label_set_text(s_test_state_lbl, tested ? "已检测" : "未检测");
            lv_obj_set_style_text_color(s_test_state_lbl, ui_color(tested ? UI_COLOR_GREEN : UI_COLOR_TEXT2), 0);
        }
        (void)err;
        return true;
    }
    if (key_id == YJC_KEY_B_ID) {
        s_diag_state = DIAG_STATE_DETAIL;
        s_diag_detail_sel = 0;
        diag_rebuild();
        return true;
    }
    return true;
}

static void diag_check_build(void)
{
    if (s_diag_item == DIAG_DEV_MOTOR) {
        diag_motor_test_build();
        return;
    }
    if (s_diag_item == DIAG_DEV_SPEAKER) {
        diag_speaker_test_build();
        return;
    }
    diag_test_rows_clear();
    diag_kv_t kv[8];
    s_diag_kv_n = diag_collect_check(s_diag_item, kv, 8);
    for (uint8_t i = 0; i < s_diag_kv_n; i++) {
        s_diag_val[i] = diag_value_label(s_level2, 30 + i * 29, kv[i].label);
        lv_label_set_text(s_diag_val[i], kv[i].value);
    }
}

static void diag_check_refresh(void)
{
    if (s_diag_state != DIAG_STATE_CHECK || s_diag_item == DIAG_DEV_MOTOR || s_diag_item == DIAG_DEV_SPEAKER) {
        return;
    }
    diag_kv_t kv[8];
    uint8_t n = diag_collect_check(s_diag_item, kv, 8);
    if (n > s_diag_kv_n) {
        n = s_diag_kv_n;
    }
    for (uint8_t i = 0; i < n; i++) {
        text_update(s_diag_val[i], kv[i].value);
    }
}

static void diag_key_create(uint8_t idx, int x, int y, int w, int h, bool circle)
{
    lv_obj_t *box = plain(s_level2, UI_COLOR_CARD, circle ? LV_RADIUS_CIRCLE : 6);
    lv_obj_set_size(box, w, h);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_style_border_width(box, 1, 0);
    lv_obj_set_style_border_color(box, ui_color(UI_COLOR_BORDER), 0);
    lv_obj_t *lbl = text(box, k_diag_key_names[idx], UI_COLOR_TEXT2);
    lv_obj_center(lbl);
    s_diag_key_box[idx] = box;
    s_diag_key_lbl[idx] = lbl;
    s_diag_key_prev[idx] = 0xFFu;
}

static void diag_keys_build(void)
{
    /* 肩键圆形；方向/XYAB/View/Menu 圆角矩形；全部位于底部提示条上方 */
    diag_key_create(YJC_KEY_L1_ID, 20, 32, 30, 30, true);
    diag_key_create(YJC_KEY_L2_ID, 58, 32, 30, 30, true);
    diag_key_create(YJC_KEY_R2_ID, 152, 32, 30, 30, true);
    diag_key_create(YJC_KEY_R1_ID, 190, 32, 30, 30, true);

    diag_key_create(YJC_KEY_UP_ID, 104, 70, 32, 22, false);
    diag_key_create(YJC_KEY_LEFT_ID, 44, 95, 32, 22, false);
    diag_key_create(YJC_KEY_RIGHT_ID, 164, 95, 32, 22, false);
    diag_key_create(YJC_KEY_DOWN_ID, 104, 120, 32, 22, false);

    diag_key_create(YJC_KEY_Y_ID, 103, 152, 34, 22, false);
    diag_key_create(YJC_KEY_X_ID, 43, 176, 34, 22, false);
    diag_key_create(YJC_KEY_B_ID, 163, 176, 34, 22, false);
    diag_key_create(YJC_KEY_A_ID, 103, 200, 34, 22, false);

    diag_key_create(YJC_KEY_VIEW_ID, 24, 238, 72, 22, false);
    diag_key_create(YJC_KEY_MENU_ID, 144, 238, 72, 22, false);
}

static void diag_keys_tick(void)
{
    yjc_input_snapshot_t in;
    if (!yjc_input_snapshot(&in)) {
        return;
    }
    for (uint8_t i = 0; i < YJC_KEY_COUNT; i++) {
        uint8_t down = in.keys[i].down ? 1u : 0u;
        if (down == s_diag_key_prev[i]) {
            continue;
        }
        s_diag_key_prev[i] = down;
        if (down) {
            lv_obj_set_style_bg_color(s_diag_key_box[i], ui_color(UI_COLOR_SEL), 0);
            lv_obj_set_style_bg_opa(s_diag_key_box[i], LV_OPA_COVER, 0);
            lv_obj_set_style_text_color(s_diag_key_lbl[i], ui_color(UI_COLOR_TEXT), 0);
        } else {
            lv_obj_set_style_bg_color(s_diag_key_box[i], ui_color(UI_COLOR_CARD), 0);
            lv_obj_set_style_text_color(s_diag_key_lbl[i], ui_color(UI_COLOR_TEXT2), 0);
        }
    }
}

static void diag_display_build(void)
{
    uint8_t idx = s_diag_disp_color < 6u ? s_diag_disp_color : 0u;
    bool bars = (idx == 5u);
    uint32_t bgc = bars ? UI_COLOR_BLACK : k_diag_disp_colors[idx];
    lv_obj_t *bg = plain(s_level2, bgc, 0);
    lv_obj_set_size(bg, 240, 300);
    lv_obj_set_pos(bg, 0, 0);
    lv_obj_set_scrollable(bg, false);
    if (bars) {
        static const uint32_t bar_colors[7] = {0xFFFFFF, 0xFFFF00, 0x00FFFF, 0x00FF00, 0xFF00FF, 0xFF0000, 0x0000FF};
        for (int i = 0; i < 7; i++) {
            lv_obj_t *bar = plain(bg, bar_colors[i], 0);
            lv_obj_set_size(bar, 35, 300);
            lv_obj_set_pos(bar, i * 35, 0);
        }
    }
    char txt[64];
    lv_snprintf(txt, sizeof(txt), "显示测试：%s  A 下一色  B 返回", k_diag_disp_names[idx]);
    if (bars) {
        lv_obj_t *strip = plain(bg, UI_COLOR_BLACK, 0);
        lv_obj_set_size(strip, 240, 22);
        lv_obj_set_pos(strip, 0, 0);
        lv_obj_set_style_bg_opa(strip, LV_OPA_60, 0);
    }
    uint32_t tcol = (idx == 3u) ? UI_COLOR_BLACK : UI_COLOR_TEXT;
    lv_obj_t *lbl = text(bg, txt, tcol);
    lv_obj_set_width(lbl, 230);
    lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(lbl, LV_ALIGN_TOP_MID, 0, 5);
}

static const char *diag_axis_point_tip(uint8_t axis, bool second)
{
    if (axis == YJC_AXIS_LX || axis == YJC_AXIS_RX) {
        return second ? "右推到底按 A 采样" : "左推到底按 A 采样";
    }
    if (axis == YJC_AXIS_LY || axis == YJC_AXIS_RY) {
        return second ? "下推到底按 A 采样" : "上推到底按 A 采样";
    }
    return second ? "右拧到底按 A 采样" : "左拧到底按 A 采样";
}

static bool diag_axis_range_valid(uint8_t axis, int16_t a, int16_t b, int16_t *mn_out, int16_t *mx_out)
{
    int16_t mn = a < b ? a : b;
    int16_t mx = a > b ? a : b;
    int16_t zero = 0;
    yjc_input_calib_get(axis, &zero, NULL, NULL);
    if (mn >= mx || mn >= zero || mx <= zero) {
        return false;
    }
    *mn_out = mn;
    *mx_out = mx;
    return true;
}

static void diag_axis_cal_build(void)
{
    s_cal_raw_lbl = NULL;
    if (s_cal_step == DIAG_CAL_INTRO) {
        (void)page_row_at(s_level2, 30, "方式", s_diag_item == DIAG_DEV_STICKS ? "回中零点 + 两端" : "两端行程", false);
        (void)page_row_at(s_level2, 64, "操作", "A 开始", false);
        (void)page_row_at(s_level2, 98, "取消", "B 不保存", false);
    } else if (s_cal_step == DIAG_CAL_ZERO) {
        (void)page_row_at(s_level2, 30, "状态", "零点采集中", false);
        (void)page_row_at(s_level2, 64, "提示", "请松开摇杆回中", false);
    } else if (s_cal_step == DIAG_CAL_DONE) {
        (void)page_row_at(s_level2, 30, "结果", s_cal_saved_ok ? "已保存" : "保存失败", false);
        (void)page_row_at(s_level2, 64, "操作", "A / B 返回", false);
    } else {
        bool second = (s_cal_step == DIAG_CAL_EP2_READY || s_cal_step == DIAG_CAL_EP2_SAMPLING);
        const char *tip;
        if (s_cal_step == DIAG_CAL_EP1_SAMPLING || s_cal_step == DIAG_CAL_EP2_SAMPLING) {
            tip = s_diag_item == DIAG_DEV_STICKS ? "采样中 保持推到底" : "采样中 保持拧到底";
        } else if (s_cal_step == DIAG_CAL_RETRY) {
            tip = s_cal_msg;
        } else {
            tip = diag_axis_point_tip(s_cal_axis, second);
        }
        char axis[24];
        if (s_diag_item == DIAG_DEV_KNOBS) {
            lv_snprintf(axis, sizeof(axis), "%s", k_diag_axis_names[s_cal_axis]);
        } else {
            lv_snprintf(axis, sizeof(axis), "%s %s", k_diag_devs[s_diag_item].label, k_diag_axis_names[s_cal_axis]);
        }
        (void)page_row_at(s_level2, 30, "当前轴", axis, false);
        (void)page_row_at(s_level2, 64, "提示", tip, false);
        s_cal_raw_lbl = diag_value_label(s_level2, 98, "当前原码");
        uint16_t raw[YJC_AXIS_COUNT] = {0};
        yjc_input_get_raw_axes(raw);
        char b[16];
        lv_snprintf(b, sizeof(b), "%u", (unsigned)raw[s_cal_axis]);
        lv_label_set_text(s_cal_raw_lbl, b);
    }
}

static int bat_cal_target_mv(void);

static void diag_bat_cal_build(void)
{
    yjc_power_snapshot_t pw;
    bool pw_ok = yjc_power_snapshot(&pw);
    char cur[24];
    if (pw_ok) {
        lv_snprintf(cur, sizeof(cur), "%u mV", (unsigned)pw.mv);
    } else {
        lv_snprintf(cur, sizeof(cur), "--");
    }
    char fac[24];
    fmt_scale(fac, sizeof(fac), yjc_power_bat_cal_get());
    char tgt[32];
    int p = 0;
    for (int i = 0; i < 4; i++) {
        if (i == s_bat_pos) {
            tgt[p++] = '[';
        }
        tgt[p++] = (char)('0' + s_bat_digits[i]);
        if (i == s_bat_pos) {
            tgt[p++] = ']';
        }
    }
    tgt[p] = '\0';
    char tgtv[40];
    lv_snprintf(tgtv, sizeof(tgtv), "%s mV", tgt);
    char pending[24];
    fmt_scale(pending, sizeof(pending), s_bat_pending_q16);
    (void)page_row_at(s_level2, 30, "当前电压", cur, false);
    (void)page_row_at(s_level2, 64, "当前系数", fac, false);
    if (s_bat_step == 0u) {
        lv_obj_t *trow = page_row_at(s_level2, 98, "外部电压", tgtv, false);
        lv_obj_t *tval = lv_obj_get_child(trow, 1);
        if (tval != NULL) {
            lv_obj_set_style_text_color(tval, ui_color(UI_COLOR_ACCENT), 0);
        }
        (void)page_row_at(s_level2, 132, "状态", s_bat_msg, false);
        (void)page_row_at(s_level2, 166, "校准状态", yjc_power_bat_cal_is_saved() ? "已校准" : "默认系数", false);
    } else if (s_bat_step == 1u) {
        char raw[24];
        lv_snprintf(raw, sizeof(raw), "%d mV", bat_cal_target_mv());
        (void)page_row_at(s_level2, 98, "目标电压", raw, false);
        (void)page_row_at(s_level2, 132, "新系数", pending, false);
        (void)page_row_at(s_level2, 166, "状态", s_bat_msg, false);
    } else {
        char raw[24];
        lv_snprintf(raw, sizeof(raw), "%d mV", bat_cal_target_mv());
        (void)page_row_at(s_level2, 98, "目标电压", raw, false);
        (void)page_row_at(s_level2, 132, "新系数", fac, false);
        (void)page_row_at(s_level2, 166, "状态", s_bat_msg, false);
    }
}

static void diag_mpu_cal_build(void)
{
    const char *st = "静置后按 A 采样";
    if (s_diag_mpu_cal_step == 0u) {
        st = (s_diag_mpu_cal_err == ESP_OK) ? "静置后按 A 采样" : "采样失败";
    } else if (s_diag_mpu_cal_step == 1u) {
        st = (s_diag_mpu_cal_err == ESP_OK) ? "待保存" : "保存失败";
    } else {
        st = "已保存";
    }
    (void)page_row_at(s_level2, 30, "状态", st, false);
    for (int i = 0; i < 3; i++) {
        char lb[16];
        char val[16];
        lv_snprintf(lb, sizeof(lb), "零偏 %c", 'X' + i);
        if (s_diag_mpu_cal_step >= 1u) {
            lv_snprintf(val, sizeof(val), "%d", s_diag_mpu_cal_result[i]);
        } else {
            lv_snprintf(val, sizeof(val), "--");
        }
        (void)page_row_at(s_level2, 64 + i * 34, lb, val, false);
    }
    const char *op =
        (s_diag_mpu_cal_step == 0u) ? "A 采样" : (s_diag_mpu_cal_step == 1u ? "A 保存 / B 取消" : "A / B 返回");
    (void)page_row_at(s_level2, 166, "操作", op, false);
}

static void diag_bat_cal_init(void)
{
    yjc_power_snapshot_t pw;
    int mv = yjc_power_snapshot(&pw) ? (int)pw.mv : 8000;
    if (mv < 0) {
        mv = 0;
    }
    if (mv > 9999) {
        mv = 9999;
    }
    s_bat_digits[0] = (uint8_t)(mv / 1000 % 10);
    s_bat_digits[1] = (uint8_t)(mv / 100 % 10);
    s_bat_digits[2] = (uint8_t)(mv / 10 % 10);
    s_bat_digits[3] = (uint8_t)(mv % 10);
    s_bat_pos = 0;
    s_bat_step = 0;
    s_bat_pending_q16 = yjc_power_bat_cal_get();
    lv_snprintf(s_bat_msg, sizeof(s_bat_msg), "未保存");
}

static int bat_cal_target_mv(void)
{
    return (int)s_bat_digits[0] * 1000 + (int)s_bat_digits[1] * 100 + (int)s_bat_digits[2] * 10 + s_bat_digits[3];
}

static void diag_rgb_apply(void)
{
    uint32_t c = k_diag_rgb_colors[s_diag_rgb_idx < 5u ? s_diag_rgb_idx : 0u];
    yjc_led_set_test_rgb((uint8_t)((c >> 16) & 0xFFu), (uint8_t)((c >> 8) & 0xFFu), (uint8_t)(c & 0xFFu));
}

static void diag_rebuild(void)
{
    settings_page_build();
}

static void diag_enter_check(void)
{
    uint32_t ms = (uint32_t)(esp_timer_get_time() / 1000);
    s_diag_last_ms = ms;
    s_diag_slow_ms = ms;
    if (s_diag_item == DIAG_DEV_KEYS) {
        s_diag_state = DIAG_STATE_KEYS;
        diag_rebuild();
        return;
    }
    if (s_diag_item == DIAG_DEV_DISPLAY) {
        s_diag_disp_color = 0;
        s_diag_state = DIAG_STATE_DISPLAY;
        diag_rebuild();
        return;
    }
    if (s_diag_item == DIAG_DEV_RGB) {
        s_diag_rgb_active = true;
        s_diag_rgb_idx = 0;
        diag_rgb_apply();
    } else if (s_diag_item == DIAG_DEV_NVS) {
        s_diag_nvs_tested = false;
        s_diag_nvs_err = ESP_FAIL;
        s_diag_nvs_read_err = yjc_diag_nvs_read_check();
        s_diag_nvs_read_valid = true;
    } else if (s_diag_item == DIAG_DEV_MOTOR) {
        s_motor_row_sel = 0;
    } else if (s_diag_item == DIAG_DEV_SPEAKER) {
        s_spk_row_sel = 0;
    } else {
        diag_slow_refresh(s_diag_item);
    }
    s_diag_state = DIAG_STATE_CHECK;
    diag_rebuild();
}

static void diag_enter_cal(void)
{
    s_cal_step = DIAG_CAL_INTRO;
    s_cal_saved_ok = false;
    s_cal_msg[0] = '\0';
    if (s_diag_item == DIAG_DEV_STICKS) {
        s_cal_first_axis = 0;
        s_cal_axis_count = 4;
        s_diag_state = DIAG_STATE_AXIS_CAL;
    } else if (s_diag_item == DIAG_DEV_KNOBS) {
        s_cal_first_axis = YJC_AXIS_KNOB_L;
        s_cal_axis_count = 2;
        s_diag_state = DIAG_STATE_AXIS_CAL;
    } else if (s_diag_item == DIAG_DEV_BATTERY) {
        diag_bat_cal_init();
        s_diag_state = DIAG_STATE_BAT_CAL;
    } else if (s_diag_item == DIAG_DEV_MPU) {
        s_diag_mpu_cal_step = 0;
        s_diag_mpu_cal_err = ESP_OK;
        memset(s_diag_mpu_cal_result, 0, sizeof(s_diag_mpu_cal_result));
        s_diag_state = DIAG_STATE_MPU_CAL;
    }
    diag_rebuild();
}

static void diag_axis_cal_cancel(void)
{
    if (s_cal_step == DIAG_CAL_ZERO) {
        yjc_input_calib_cancel_zero();
    } else if (s_cal_step == DIAG_CAL_EP1_SAMPLING || s_cal_step == DIAG_CAL_EP2_SAMPLING) {
        yjc_input_calib_cancel_point();
    }
    if (s_cal_step >= DIAG_CAL_ZERO && s_cal_step <= DIAG_CAL_RETRY) {
        yjc_input_calib_set_all(&s_cal_backup); /* 未保存改动全部回滚 */
    }
    s_cal_step = DIAG_CAL_INTRO;
}

static bool diag_key(uint8_t key_id)
{
    if (s_diag_state == DIAG_STATE_LIST) {
        if (key_id == YJC_KEY_UP_ID || key_id == YJC_KEY_DOWN_ID) {
            uint8_t old_sel = s_diag_sel;
            s_diag_sel =
                (uint8_t)((s_diag_sel + (key_id == YJC_KEY_DOWN_ID ? 1u : DIAG_DEV_COUNT - 1u)) % DIAG_DEV_COUNT);
            diag_list_set_sel(old_sel, s_diag_sel);
        } else if (key_id == YJC_KEY_A_ID) {
            s_diag_item = s_diag_sel;
            s_diag_detail_sel = 0;
            s_diag_nvs_tested = false;
            s_diag_nvs_err = ESP_FAIL;
            diag_probe_all();
            s_diag_state = DIAG_STATE_DETAIL;
            diag_rebuild();
        } else if (key_id == YJC_KEY_B_ID) {
            s_set_view = 0;
            s_set_sel = s_set_back_sel;
            diag_rebuild();
        }
        return true;
    }
    if (s_diag_state == DIAG_STATE_DETAIL) {
        if ((key_id == YJC_KEY_UP_ID || key_id == YJC_KEY_DOWN_ID) && k_diag_devs[s_diag_item].calibratable) {
            uint8_t old_sel = s_diag_detail_sel;
            s_diag_detail_sel = (uint8_t)(s_diag_detail_sel ^ 1u);
            diag_detail_set_sel(old_sel, s_diag_detail_sel);
        } else if (key_id == YJC_KEY_A_ID) {
            if (s_diag_detail_sel == 1u && k_diag_devs[s_diag_item].calibratable) {
                diag_enter_cal();
            } else {
                diag_enter_check();
            }
        } else if (key_id == YJC_KEY_B_ID) {
            s_diag_sel = s_diag_item;
            diag_probe_all();
            s_diag_state = DIAG_STATE_LIST;
            diag_rebuild();
        }
        return true;
    }
    if (s_diag_state == DIAG_STATE_CHECK) {
        if (s_diag_item == DIAG_DEV_MOTOR || s_diag_item == DIAG_DEV_SPEAKER) {
            return diag_test_key(key_id);
        }
        if (key_id == YJC_KEY_B_ID) {
            if (s_diag_item == DIAG_DEV_RGB) {
                yjc_led_clear_test();
                s_diag_rgb_active = false;
            }
            s_diag_state = DIAG_STATE_DETAIL;
            s_diag_detail_sel = 0;
            diag_rebuild();
            return true;
        }
        if (key_id == YJC_KEY_A_ID) {
            if (s_diag_item == DIAG_DEV_RGB) {
                s_diag_rgb_idx = (uint8_t)((s_diag_rgb_idx + 1u) % 5u);
                diag_rgb_apply();
                diag_rebuild();
            } else if (s_diag_item == DIAG_DEV_NVS) {
                s_diag_nvs_err = yjc_diag_nvs_test(); /* 仅写 selftest 命名空间 */
                s_diag_nvs_tested = true;
                diag_rebuild();
            }
        }
        return true;
    }
    if (s_diag_state == DIAG_STATE_DISPLAY) {
        if (key_id == YJC_KEY_A_ID) {
            s_diag_disp_color = (uint8_t)((s_diag_disp_color + 1u) % 6u);
            diag_rebuild();
        } else if (key_id == YJC_KEY_B_ID) {
            s_diag_state = DIAG_STATE_DETAIL;
            s_diag_detail_sel = 0;
            diag_rebuild();
        }
        return true;
    }
    if (s_diag_state == DIAG_STATE_AXIS_CAL) {
        if (key_id == YJC_KEY_A_ID) {
            if (s_cal_step == DIAG_CAL_INTRO) {
                yjc_input_calib_get_all(&s_cal_backup);
                s_cal_msg[0] = '\0';
                if (s_diag_item == DIAG_DEV_STICKS) {
                    yjc_input_calib_start_zero(2000u);
                    s_cal_step = DIAG_CAL_ZERO;
                } else {
                    s_cal_axis = s_cal_first_axis;
                    s_cal_step = DIAG_CAL_EP1_READY;
                }
                diag_rebuild();
            } else if (s_cal_step == DIAG_CAL_EP1_READY || s_cal_step == DIAG_CAL_EP2_READY) {
                yjc_input_calib_start_point(s_cal_axis, DIAG_CAL_POINT_MS);
                s_cal_step = (s_cal_step == DIAG_CAL_EP1_READY) ? DIAG_CAL_EP1_SAMPLING : DIAG_CAL_EP2_SAMPLING;
                diag_rebuild();
            } else if (s_cal_step == DIAG_CAL_RETRY) {
                s_cal_step = DIAG_CAL_EP1_READY;
                diag_rebuild();
            } else if (s_cal_step == DIAG_CAL_DONE) {
                s_diag_state = DIAG_STATE_DETAIL;
                s_diag_detail_sel = 1;
                diag_probe_all();
                diag_rebuild();
            }
            return true;
        }
        if (key_id == YJC_KEY_B_ID) {
            if (s_cal_step == DIAG_CAL_DONE) {
                s_diag_state = DIAG_STATE_DETAIL;
                s_diag_detail_sel = 1;
                diag_probe_all();
            } else {
                diag_axis_cal_cancel();
                s_diag_state = DIAG_STATE_DETAIL;
                s_diag_detail_sel = 1;
            }
            diag_rebuild();
        }
        return true;
    }
    if (s_diag_state == DIAG_STATE_BAT_CAL) {
        if (s_bat_step == 0u) {
            if (key_id == YJC_KEY_LEFT_ID && s_bat_pos > 0u) {
                s_bat_pos--;
                diag_rebuild();
            } else if (key_id == YJC_KEY_RIGHT_ID && s_bat_pos < 3u) {
                s_bat_pos++;
                diag_rebuild();
            } else if (key_id == YJC_KEY_UP_ID || key_id == YJC_KEY_DOWN_ID) {
                int d = s_bat_digits[s_bat_pos];
                d = (d + (key_id == YJC_KEY_UP_ID ? 1 : 9)) % 10;
                s_bat_digits[s_bat_pos] = (uint8_t)d;
                lv_snprintf(s_bat_msg, sizeof(s_bat_msg), "未保存");
                diag_rebuild();
            } else if (key_id == YJC_KEY_A_ID) {
                int target = bat_cal_target_mv();
                yjc_power_snapshot_t pw;
                bool ok = false;
                if (target >= 4000 && target <= 9000 && yjc_power_snapshot(&pw) && pw.mv > 0u) {
                    int64_t nq = (int64_t)yjc_power_bat_cal_get() * target / (int)pw.mv;
                    if (nq >= 32768 && nq <= 131072) {
                        s_bat_pending_q16 = (int32_t)nq;
                        s_bat_step = 1;
                        lv_snprintf(s_bat_msg, sizeof(s_bat_msg), "待保存");
                        ok = true;
                    }
                }
                if (!ok) {
                    lv_snprintf(s_bat_msg, sizeof(s_bat_msg), "目标无效");
                }
                diag_rebuild();
            } else if (key_id == YJC_KEY_B_ID) {
                s_diag_state = DIAG_STATE_DETAIL;
                s_diag_detail_sel = 1;
                diag_rebuild();
            }
            return true;
        }
        if (s_bat_step == 1u) {
            if (key_id == YJC_KEY_A_ID) {
                if (yjc_power_bat_cal_set(s_bat_pending_q16) == ESP_OK) {
                    lv_snprintf(s_bat_msg, sizeof(s_bat_msg), "已保存");
                    log_add("操作: 电池标定");
                    s_bat_step = 2;
                } else {
                    lv_snprintf(s_bat_msg, sizeof(s_bat_msg), "保存失败");
                }
                diag_rebuild();
            } else if (key_id == YJC_KEY_B_ID) {
                s_diag_state = DIAG_STATE_DETAIL;
                s_diag_detail_sel = 1;
                diag_rebuild();
            }
            return true;
        }
        if (s_bat_step == 2u && (key_id == YJC_KEY_A_ID || key_id == YJC_KEY_B_ID)) {
            s_diag_state = DIAG_STATE_DETAIL;
            s_diag_detail_sel = 1;
            diag_probe_all();
            diag_rebuild();
        }
        return true;
    }
    if (s_diag_state == DIAG_STATE_MPU_CAL) {
        if (key_id == YJC_KEY_A_ID) {
            if (s_diag_mpu_cal_step == 0u) {
                s_diag_mpu_cal_err = yjc_diag_mpu_cal_sample(s_diag_mpu_cal_result);
                if (s_diag_mpu_cal_err == ESP_OK) {
                    s_diag_mpu_cal_step = 1;
                }
                diag_rebuild();
            } else if (s_diag_mpu_cal_step == 1u) {
                s_diag_mpu_cal_err = yjc_diag_mpu_cal_save(s_diag_mpu_cal_result);
                if (s_diag_mpu_cal_err == ESP_OK) {
                    s_diag_mpu_cal_step = 2;
                    log_add("操作: MPU标定");
                }
                diag_rebuild();
            } else {
                s_diag_state = DIAG_STATE_DETAIL;
                s_diag_detail_sel = 1;
                diag_probe_all();
                diag_rebuild();
            }
            return true;
        }
        if (key_id == YJC_KEY_B_ID) {
            s_diag_state = DIAG_STATE_DETAIL;
            s_diag_detail_sel = 1;
            if (s_diag_mpu_cal_step == 2u) {
                diag_probe_all();
            }
            diag_rebuild();
        }
        return true;
    }
    return true;
}

static void about_scroll_step(uint8_t key_id, int32_t step)
{
    if (s_about_scroll == NULL) {
        return;
    }
    /* LVGL：dy<0 向下看（页面上滚），dy>0 向上看（页面下滚）；bounded 自动夹在顶/底 */
    int32_t dy = (key_id == YJC_KEY_UP_ID) ? step : -step;
    lv_obj_scroll_by_bounded(s_about_scroll, 0, dy, LV_ANIM_OFF);
}

static void about_tick(void)
{
    if (s_about_hold_key == YJC_KEY_UP_ID || s_about_hold_key == YJC_KEY_DOWN_ID) {
        about_scroll_step(s_about_hold_key, 12);
    }
}

static bool about_key(uint8_t key_id)
{
    if (key_id == YJC_KEY_UP_ID || key_id == YJC_KEY_DOWN_ID) {
        s_about_hold_key = 0xFFu;
        about_scroll_step(key_id, 30);
        return true;
    }
    if (key_id == YJC_KEY_B_ID) {
        s_about_hold_key = 0xFFu;
        s_set_view = 0;
        s_set_sel = s_set_back_sel;
        settings_page_build();
        return true;
    }
    return true;
}

static void fmt_mb_pair(char *out, size_t len, uint32_t used, uint32_t total)
{
    uint64_t u100 = (uint64_t)used * 100u / (1024u * 1024u);
    uint64_t t100 = (uint64_t)total * 100u / (1024u * 1024u);
    lv_snprintf(out, len, "%u.%02u/%u.%02uMB", (unsigned)(u100 / 100u), (unsigned)(u100 % 100u),
                (unsigned)(t100 / 100u), (unsigned)(t100 % 100u));
}

static const char *settings_hint(void)
{
    if (s_set_view == 0u) {
        return "↑↓ 选择  A 进入  B 返回";
    }
    if (s_set_view == 1u) {
        if (s_diag_state == DIAG_STATE_LIST) {
            return "↑↓ 选择  A 进入  B 返回";
        }
        if (s_diag_state == DIAG_STATE_DETAIL) {
            return "↑↓ 选择  A 进入  B 返回";
        }
        if (s_diag_state == DIAG_STATE_CHECK) {
            if (s_diag_item == DIAG_DEV_RGB) {
                return "A 切换颜色  B 返回";
            }
            if (s_diag_item == DIAG_DEV_SPEAKER || s_diag_item == DIAG_DEV_MOTOR) {
                return "↑↓ 选择 ←→ 调整 A 测试 B 返回";
            }
            if (s_diag_item == DIAG_DEV_NVS) {
                return "A 读写测试  B 返回";
            }
            return "实时监测  B 返回";
        }
        if (s_diag_state == DIAG_STATE_KEYS) {
            return "按键测试 长按 Menu 退出";
        }
        if (s_diag_state == DIAG_STATE_DISPLAY) {
            return "A 下一色  B 返回";
        }
        if (s_diag_state == DIAG_STATE_AXIS_CAL) {
            if (s_cal_step == DIAG_CAL_INTRO) {
                return "A 开始  B 取消";
            }
            if (s_cal_step == DIAG_CAL_ZERO) {
                return "零点采集中...";
            }
            if (s_cal_step == DIAG_CAL_EP1_READY || s_cal_step == DIAG_CAL_EP2_READY) {
                return s_diag_item == DIAG_DEV_STICKS ? "推到底按 A 采样  B 取消" : "拧到底按 A 采样  B 取消";
            }
            if (s_cal_step == DIAG_CAL_EP1_SAMPLING || s_cal_step == DIAG_CAL_EP2_SAMPLING) {
                return s_diag_item == DIAG_DEV_STICKS ? "采样中 保持推到底" : "采样中 保持拧到底";
            }
            if (s_cal_step == DIAG_CAL_RETRY) {
                return "A 重采当前轴  B 取消";
            }
            return "A / B 返回";
        }
        if (s_diag_state == DIAG_STATE_BAT_CAL) {
            if (s_bat_step == 0u) {
                return "←→ 选位 ↑↓ 调值 A 预览 B 取消";
            }
            if (s_bat_step == 1u) {
                return "A 保存  B 取消";
            }
            return "A / B 返回";
        }
        if (s_diag_state == DIAG_STATE_MPU_CAL) {
            if (s_diag_mpu_cal_step == 0u) {
                return "静置后按 A 采样  B 取消";
            }
            if (s_diag_mpu_cal_step == 1u) {
                return "A 保存  B 取消";
            }
            return "A / B 返回";
        }
    }
    if (s_set_view == 3u) {
        return "↑↓ 选择  A 调整  B 返回";
    }
    if (s_set_view == 4u) {
        return "↑↓ 滚动  B 返回";
    }
    if (s_set_view == 5u) {
        return "B 返回";
    }
    if (s_set_view == 6u) {
        return "A 确认  B 取消";
    }
    if (s_set_view == 7u) {
        return "X 清空  B 返回";
    }
    return "B 返回";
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
    s_about_scroll = NULL;
    s_diag_scroll = NULL;

    /* 显示屏全屏测试：不画导航栏，直接铺满内容区 */
    if (s_set_view == 1u && s_diag_state == DIAG_STATE_DISPLAY) {
        diag_display_build();
        return;
    }

    /* 系统设置各级子页均显示面包屑 */
    static char path_buf[96];
    const char *path = "/";
    if (s_set_view == 1u) {
        if (s_diag_state == DIAG_STATE_LIST) {
            path = "/ 设备检测&校准";
        } else if (s_diag_state == DIAG_STATE_DETAIL) {
            lv_snprintf(path_buf, sizeof(path_buf), "/ 设备检测&校准 / %s", k_diag_devs[s_diag_item].label);
            path = path_buf;
        } else if (s_diag_state == DIAG_STATE_CHECK || s_diag_state == DIAG_STATE_KEYS) {
            lv_snprintf(path_buf, sizeof(path_buf), "/ 设备检测&校准 / %s / 检测", k_diag_devs[s_diag_item].label);
            path = path_buf;
        } else if (s_diag_state == DIAG_STATE_DISPLAY) {
            path = "/ 设备检测&校准 / 显示屏 / 检测";
        } else if (s_diag_state == DIAG_STATE_AXIS_CAL || s_diag_state == DIAG_STATE_BAT_CAL ||
                   s_diag_state == DIAG_STATE_MPU_CAL) {
            lv_snprintf(path_buf, sizeof(path_buf), "/ 设备检测&校准 / %s / 校准", k_diag_devs[s_diag_item].label);
            path = path_buf;
        } else {
            path = "/ 设备检测&校准";
        }
    } else if (s_set_view == 3u) {
        path = "/ 功能设置";
    } else if (s_set_view == 4u) {
        path = "/ 关于";
    } else if (s_set_view == 5u) {
        path = "/ 存储空间";
    } else if (s_set_view == 6u) {
        path = "/ 恢复出厂";
    } else if (s_set_view == 7u) {
        path = "/ 故障日志";
    }
    navbar(s_level2, path);

    if (s_set_view == 1u) {
        if (s_diag_state == DIAG_STATE_LIST) {
            diag_list_build();
        } else if (s_diag_state == DIAG_STATE_DETAIL) {
            diag_detail_build();
        } else if (s_diag_state == DIAG_STATE_CHECK) {
            diag_check_build();
        } else if (s_diag_state == DIAG_STATE_KEYS) {
            diag_keys_build();
        } else if (s_diag_state == DIAG_STATE_AXIS_CAL) {
            diag_axis_cal_build();
        } else if (s_diag_state == DIAG_STATE_BAT_CAL) {
            diag_bat_cal_build();
        } else if (s_diag_state == DIAG_STATE_MPU_CAL) {
            diag_mpu_cal_build();
        }
        return;
    }
    if (s_set_view == 4u) {
        about_page_build();
        return;
    }

    const int row_top = 30;

    char labels[8][40];
    char values[8][24];
    uint8_t n = 0;
    memset(values, 0, sizeof(values));
    if (s_set_view == 0) {
        lv_snprintf(labels[n], 40, "设备检测&校准");
        lv_snprintf(values[n++], 24, ">");
        lv_snprintf(labels[n], 40, "功能设置");
        lv_snprintf(values[n++], 24, ">");
        lv_snprintf(labels[n], 40, "存储空间");
        lv_snprintf(values[n++], 24, ">");
        lv_snprintf(labels[n], 40, "故障日志");
        lv_snprintf(values[n++], 24, ">");
        lv_snprintf(labels[n], 40, "恢复出厂");
        lv_snprintf(values[n++], 24, ">");
        lv_snprintf(labels[n], 40, "关于");
        lv_snprintf(values[n++], 24, ">");
    } else if (s_set_view == 3) {
        /* 分组：显示（屏背光/超时、LOGO RGB 灯/亮度）、反馈（震动静音/按键音）、其他（新手友好/DEBUG） */
        lv_snprintf(labels[n], 40, "屏背光");
        lv_snprintf(values[n++], 24, "%s", s_backlight ? "开" : "关");
        lv_snprintf(labels[n], 40, "屏背光超时");
        if (s_bl_timeout_s == 0u) {
            lv_snprintf(values[n++], 24, "关");
        } else {
            lv_snprintf(values[n++], 24, "%us", s_bl_timeout_s);
        }
        lv_snprintf(labels[n], 40, "LOGO RGB 灯");
        lv_snprintf(values[n++], 24, "%s", s_led_on ? "开" : "关");
        static const char *bri_names[YJC_LED_BRI_COUNT] = {"低", "中", "高"};
        lv_snprintf(labels[n], 40, "LOGO RGB 亮度");
        lv_snprintf(values[n++], 24, "%s", bri_names[s_led_bri < YJC_LED_BRI_COUNT ? s_led_bri : YJC_LED_BRI_MID]);
        lv_snprintf(labels[n], 40, "震动静音");
        lv_snprintf(values[n++], 24, "%s", s_muted ? "开" : "关");
        lv_snprintf(labels[n], 40, "按键音");
        lv_snprintf(values[n++], 24, "%s", s_beep ? "开" : "关");
        lv_snprintf(labels[n], 40, "新手友好");
        lv_snprintf(values[n++], 24, "%s", s_newbie ? "开" : "关");
        lv_snprintf(labels[n], 40, "DEBUG页面");
        lv_snprintf(values[n++], 24, "%s", s_debug_page ? "开" : "关");
    } else if (s_set_view == 5) {
        yjc_storage_usage_t u;
        if (yjc_storage_get_usage(&u) == ESP_OK) {
            lv_snprintf(labels[n], 40, "当前 %s", u.active_slot);
            fmt_mb_pair(values[n++], 24, u.app_used, u.app_total);
            lv_snprintf(labels[n], 40, "备用 %s", u.other_slot);
            fmt_mb_pair(values[n++], 24, u.other_used, u.other_total);
            lv_snprintf(labels[n], 40, "NVS");
            lv_snprintf(values[n++], 24, "%u%% %u/%u", (unsigned)u.nvs_pct, (unsigned)u.nvs_used_entries,
                        (unsigned)u.nvs_total_entries);
            uint64_t a100 = (uint64_t)u.assets_total * 100u / (1024u * 1024u);
            lv_snprintf(labels[n], 40, "资源区");
            lv_snprintf(values[n++], 24, "预留%u.%02uMB", (unsigned)(a100 / 100u), (unsigned)(a100 % 100u));
            lv_snprintf(labels[n], 40, "Coredump");
            lv_snprintf(values[n++], 24, "%s", u.coredump_enabled ? "启用" : "未启用");
            lv_snprintf(labels[n], 40, "内部RAM");
            lv_snprintf(values[n++], 24, "%u/%uKB", (unsigned)((u.ram_used + 512u) / 1024u),
                        (unsigned)((u.ram_total + 512u) / 1024u));
            lv_snprintf(labels[n], 40, "PSRAM");
            fmt_mb_pair(values[n++], 24, u.psram_used, u.psram_total);
        } else {
            lv_snprintf(labels[n++], 40, "读取失败");
        }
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
    const bool selectable = (s_set_view != 5u);
    s_set_count = selectable ? n : 0u;
    if (s_set_sel >= n) {
        s_set_sel = 0;
    }
    if (s_set_view == 3u) {
        static const char *groups[3] = {"显示", "反馈", "其他"};
        static const int grp_y[3] = {24, 150, 224};
        static const int row_y[3] = {42, 168, 242};
        static const uint8_t row_cnt[3] = {4, 2, 2};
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
            s_set_rows[i] = page_row(s_level2, i, labels[i], values[i], selectable && i == s_set_sel, row_top);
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
    if (s_set_view == 1u) {
        return diag_key(key_id);
    }
    if (s_set_view == 4u) {
        return about_key(key_id);
    }
    if (s_set_view == 7u && key_id == YJC_KEY_X_ID) {
        log_clear();
        settings_page_build();
        return true;
    }
    if (key_id == YJC_KEY_DOWN_ID || key_id == YJC_KEY_UP_ID) {
        if (s_set_count > 0u) {
            uint8_t old_sel = s_set_sel;
            if (key_id == YJC_KEY_DOWN_ID) {
                s_set_sel = (uint8_t)((s_set_sel + 1u) % s_set_count);
            } else {
                s_set_sel = (uint8_t)((s_set_sel + s_set_count - 1u) % s_set_count);
            }
            row_set_selected(s_set_rows[old_sel], false);
            row_set_selected(s_set_rows[s_set_sel], true);
        }
        return true;
    }
    if (key_id == YJC_KEY_A_ID) {
        if (s_set_view == 0) {
            if (s_set_sel <= 5u) {
                s_set_back_sel = s_set_sel;
            }
            if (s_set_sel == 0) {
                s_set_view = 1;
                s_diag_state = DIAG_STATE_LIST;
                s_diag_sel = 0;
                s_diag_item = 0;
                s_diag_detail_sel = 0;
                s_diag_nvs_tested = false;
                s_diag_nvs_err = ESP_FAIL;
                diag_probe_all();
            } else if (s_set_sel == 1) {
                s_set_view = 3;
            } else if (s_set_sel == 2) {
                s_set_view = 5;
            } else if (s_set_sel == 3) {
                s_set_view = 7;
            } else if (s_set_sel == 4) {
                s_set_view = 6;
            } else if (s_set_sel == 5) {
                s_set_view = 4;
            }
            s_set_sel = 0;
            settings_page_build();
        } else if (s_set_view == 3) {
            if (s_set_sel == 0) {
                s_backlight = !s_backlight;
                (void)io_backlight_set(s_backlight);
                s_bl_lit = s_backlight;
                s_last_activity_us = esp_timer_get_time();
                s_bl_sleeping = false;
            } else if (s_set_sel == 1) {
                s_bl_timeout_s = (s_bl_timeout_s == 0u) ? 30u : ((s_bl_timeout_s == 30u) ? 60u : 0u);
                cfg_set_u8("blto", s_bl_timeout_s == 0u ? 0u : (s_bl_timeout_s == 30u ? 30u : 60u));
            } else if (s_set_sel == 2) {
                s_led_on = !s_led_on;
                yjc_led_set_enabled(s_led_on);
                cfg_set_u8(YJC_NVS_KEY_LED_ON, s_led_on ? 1u : 0u);
            } else if (s_set_sel == 3) {
                s_led_bri = (uint8_t)((s_led_bri + 1u) % YJC_LED_BRI_COUNT);
                yjc_led_set_brightness((yjc_led_brightness_t)s_led_bri);
                cfg_set_u8(YJC_NVS_KEY_LED_BRI, s_led_bri);
            } else if (s_set_sel == 4) {
                s_muted = !s_muted;
                yjc_feedback_set_mute(s_muted);
                cfg_set_u8("mute", s_muted ? 1u : 0u);
            } else if (s_set_sel == 5) {
                s_beep = !s_beep;
                yjc_feedback_set_key_beep(s_beep);
                cfg_set_u8("beep", s_beep ? 1u : 0u);
            } else if (s_set_sel == 6) {
                s_newbie = !s_newbie;
                ui_hint_set_persistent(s_newbie);
                cfg_set_u8("newbie", s_newbie ? 1u : 0u);
            } else if (s_set_sel == 7) {
                s_debug_page = !s_debug_page;
                cfg_set_u8("dbgpage", s_debug_page ? 1u : 0u);
                if (!s_debug_page && s_main_mode == MODE_DEBUG) {
                    s_main_mode = MODE_MAIN_A;
                }
            }
            log_add("操作: 功能设置");
            static const char *bri_names[YJC_LED_BRI_COUNT] = {"低", "中", "高"};
            switch (s_set_sel) {
            case 0:
                row_set_value(s_set_rows[0], s_backlight ? "开" : "关");
                break;
            case 1:
                row_set_value(s_set_rows[1], s_bl_timeout_s == 0u ? "关" : (s_bl_timeout_s == 30u ? "30s" : "60s"));
                break;
            case 2:
                row_set_value(s_set_rows[2], s_led_on ? "开" : "关");
                break;
            case 3:
                row_set_value(s_set_rows[3], bri_names[s_led_bri < YJC_LED_BRI_COUNT ? s_led_bri : YJC_LED_BRI_MID]);
                break;
            case 4:
                row_set_value(s_set_rows[4], s_muted ? "开" : "关");
                break;
            case 5:
                row_set_value(s_set_rows[5], s_beep ? "开" : "关");
                break;
            case 6:
                row_set_value(s_set_rows[6], s_newbie ? "开" : "关");
                break;
            default:
                row_set_value(s_set_rows[7], s_debug_page ? "开" : "关");
                break;
            }
        } else if (s_set_view == 6) {
            log_add("操作: 恢复出厂");
            factory_reset();
        }
        return true;
    }
    if (key_id == YJC_KEY_B_ID) {
        if (s_set_view != 0) {
            s_set_view = 0;
            s_set_sel = s_set_back_sel;
            settings_page_build();
            return true;
        }
        return false; /* 主视图：交给外层返回一级菜单 */
    }
    return true;
}

static void diag_tick(void)
{
    uint32_t ms = (uint32_t)(esp_timer_get_time() / 1000);
    if (s_diag_state == DIAG_STATE_CHECK) {
        if (ms - s_diag_last_ms >= 150u) {
            s_diag_last_ms = ms;
            if (s_diag_item == DIAG_DEV_MPU) {
                if (ms - s_diag_slow_ms >= 500u) {
                    s_diag_slow_ms = ms;
                    diag_mpu_refresh();
                }
            } else if (s_diag_item == DIAG_DEV_TCA || s_diag_item == DIAG_DEV_ADS || s_diag_item == DIAG_DEV_RF) {
                if (ms - s_diag_slow_ms >= 1000u) {
                    s_diag_slow_ms = ms;
                    diag_slow_refresh(s_diag_item);
                }
            }
            diag_check_refresh();
        }
    } else if (s_diag_state == DIAG_STATE_KEYS) {
        diag_keys_tick();
    } else if (s_diag_state == DIAG_STATE_AXIS_CAL) {
        if (s_cal_step == DIAG_CAL_ZERO && yjc_input_calib_zero_done()) {
            s_cal_axis = s_cal_first_axis;
            s_cal_step = DIAG_CAL_EP1_READY;
            settings_page_build();
        } else if (s_cal_step == DIAG_CAL_EP1_SAMPLING || s_cal_step == DIAG_CAL_EP2_SAMPLING) {
            if (yjc_input_calib_point_done()) {
                int16_t raw = 0;
                bool got = yjc_input_calib_point_get(s_cal_axis, &raw);
                if (s_cal_step == DIAG_CAL_EP1_SAMPLING) {
                    if (got) {
                        s_cal_ep_first = raw;
                        s_cal_step = DIAG_CAL_EP2_READY;
                    } else {
                        lv_snprintf(s_cal_msg, sizeof(s_cal_msg), "采样失败 按 A 重试");
                        s_cal_step = DIAG_CAL_RETRY;
                    }
                } else if (!got) {
                    lv_snprintf(s_cal_msg, sizeof(s_cal_msg), "采样失败 按 A 重试");
                    s_cal_step = DIAG_CAL_RETRY;
                } else {
                    int16_t mn = 0;
                    int16_t mx = 0;
                    if (diag_axis_range_valid(s_cal_axis, s_cal_ep_first, raw, &mn, &mx)) {
                        yjc_input_calib_set_axis_range(s_cal_axis, mn, mx);
                        if (s_cal_axis + 1u < s_cal_first_axis + s_cal_axis_count) {
                            s_cal_axis++;
                            s_cal_step = DIAG_CAL_EP1_READY;
                        } else if (yjc_input_calib_save() == ESP_OK) {
                            s_cal_saved_ok = true;
                            log_add("操作: 校准保存");
                            s_cal_step = DIAG_CAL_DONE;
                        } else {
                            yjc_input_calib_set_all(&s_cal_backup);
                            s_cal_saved_ok = false;
                            s_cal_step = DIAG_CAL_DONE;
                        }
                    } else {
                        lv_snprintf(s_cal_msg, sizeof(s_cal_msg), "行程无效 按 A 重采");
                        s_cal_step = DIAG_CAL_RETRY;
                    }
                }
                settings_page_build();
            }
        } else if (s_cal_raw_lbl != NULL && ms - s_diag_last_ms >= 150u) {
            s_diag_last_ms = ms;
            uint16_t raw[YJC_AXIS_COUNT] = {0};
            yjc_input_get_raw_axes(raw);
            char b[16];
            lv_snprintf(b, sizeof(b), "%u", (unsigned)raw[s_cal_axis]);
            text_update(s_cal_raw_lbl, b);
        }
    }
}

static void settings_page_tick(void)
{
    if (s_set_view == 1) {
        diag_tick();
    }
    if (s_set_view == 4) {
        about_tick();
    }
}

static void model_page_tick(void)
{
    extern uint32_t xTaskGetTickCount(void);
    if (s_model_view == 3u && s_ms_tab == 3u) {
        uint32_t now_s = xTaskGetTickCount() / 1000u;
        if (now_s != s_refresh_s) {
            s_refresh_s = now_s;
            model_page_build();
        }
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
    if (s_orig_log_vprintf == NULL) {
        s_orig_log_vprintf = esp_log_set_vprintf(debug_log_vprintf);
    }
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

    main_a_build(s_page_area);
    main_b_build(s_page_area);
    debug_page_build(s_page_area);
    menu_build(s_page_area);

    ui_hint_create(scr);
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
    if (s_mode == MODE_LEVEL2 && s_level2_page == 4) {
        settings_page_tick();
    }
    if (s_mode == MODE_LEVEL2 && s_level2_page == 0) {
        model_page_tick();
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
        /* 绑定状态：进行中显示轮次 n/5，结束显示结果，空闲显示已/未绑定 */
        char btxt[24];
        uint32_t bcol = UI_COLOR_TEXT2;
        yjc_model_binding_t bnd;
        bool bound = yjc_model_binding_get(yjc_model_current_index(), &bnd);
        if (lk.bind == YJC_LINK_BIND_RUNNING) {
            uint8_t rd = lk.bind_round ? lk.bind_round : 1u;
            if (rd > YJC_LINK_BIND_ROUNDS) {
                rd = YJC_LINK_BIND_ROUNDS;
            }
            lv_snprintf(btxt, sizeof(btxt), "绑定中 %u/%u", (unsigned)rd, (unsigned)YJC_LINK_BIND_ROUNDS);
            bcol = UI_COLOR_ACCENT;
        } else if (lk.bind == YJC_LINK_BIND_TIMEOUT || lk.bind == YJC_LINK_BIND_ERROR) {
            lv_snprintf(btxt, sizeof(btxt), "绑定失败  A 重绑");
            bcol = UI_COLOR_RED;
        } else if (bound) {
            lv_snprintf(btxt, sizeof(btxt), "已绑定  A 重绑");
            bcol = UI_COLOR_GREEN;
        } else {
            lv_snprintf(btxt, sizeof(btxt), "未绑定  A 绑定");
            bcol = UI_COLOR_TEXT2;
        }
        text_update(s_bind_lbl, btxt);
        lv_color_t bcol_c = ui_color(bcol);
        if (!lv_color_eq(lv_obj_get_style_text_color(s_bind_lbl, 0), bcol_c)) {
            lv_obj_set_style_text_color(s_bind_lbl, bcol_c, 0);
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
        lv_snprintf(b, sizeof(b), "TX %u.%02uV  RX --", pw.mv_est / 100, pw.mv_est % 100);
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
    if (s_level2_page == 4 && s_set_view == 1) {
        if (s_diag_state == DIAG_STATE_AXIS_CAL && s_cal_step >= DIAG_CAL_ZERO && s_cal_step <= DIAG_CAL_RETRY) {
            diag_axis_cal_cancel(); /* 离开未保存校准：停止采集并回滚 */
        }
        yjc_led_clear_test();
        s_diag_rgb_active = false;
        s_about_hold_key = 0xFFu;
        s_diag_state = DIAG_STATE_LIST;
        s_diag_detail_sel = 0;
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
    /* 按键矩阵测试为模态页：吞掉全部按键事件，长按 Menu 退出 */
    if (s_mode == MODE_LEVEL2 && s_level2_page == 4 && s_set_view == 1 && s_diag_state == DIAG_STATE_KEYS) {
        if (event_id == YJC_KEY_DOWN) {
            backlight_activity();
        }
        if (key_id == YJC_KEY_MENU_ID && event_id == YJC_KEY_LONG) {
            s_diag_state = DIAG_STATE_DETAIL;
            s_diag_detail_sel = 0;
            settings_page_build();
            ui_hint_show(settings_hint());
        }
        return;
    }
    /* 关于页自由滚屏：长按方向键连续滚动，松开即停 */
    if (s_mode == MODE_LEVEL2 && s_level2_page == 4 && s_set_view == 4u &&
        (key_id == YJC_KEY_UP_ID || key_id == YJC_KEY_DOWN_ID)) {
        if (event_id == YJC_KEY_LONG) {
            s_about_hold_key = key_id;
            about_scroll_step(key_id, 16);
            return;
        }
        if (event_id == YJC_KEY_UP) {
            if (s_about_hold_key == key_id) {
                s_about_hold_key = 0xFFu;
            }
            return;
        }
    }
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
            ui_hint_show(settings_hint());
            break;
        }
        if (s_level2_page == 0 && model_page_key(key_id)) {
            if (s_model_view == 4u) {
                ui_hint_show("A 输入  X 删除  Y 保存  B 返回");
            } else if (s_model_view == 3u) {
                if (s_ms_tab == 3u) {
                    ui_hint_show("←→ 页签  ↑↓ 选择  A 执行  B 返回");
                } else if (s_ms_tab == 2u) {
                    ui_hint_show("←→ 页签  B 返回");
                } else {
                    ui_hint_show(s_ms_edit ? "←→ 调整  A 确认" : "←→ 页签  ↑↓ 选择  A 编辑  B 返回");
                }
            } else if (s_model_view == 1u) {
                ui_hint_show("↑↓ A 切换  X 删除  Y 重命名  B 返回");
            } else {
                ui_hint_show("↑↓ 选择  A 确认  B 返回");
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
