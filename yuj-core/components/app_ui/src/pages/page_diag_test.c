#include "ui_internal.h"
static const char *const k_diag_key_names[YJC_KEY_COUNT] = {"↑", "↓",  "←",  "→",  "X",  "Y",    "A",
                                                            "B", "L1", "L2", "R1", "R2", "View", "Menu"};
static const uint32_t k_diag_disp_colors[5] = {0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF, 0x000000};
static const char *const k_diag_disp_names[6] = {"红", "绿", "蓝", "白", "黑", "彩条"};
static lv_obj_t *s_diag_key_box[YJC_KEY_COUNT];
static lv_obj_t *s_diag_key_lbl[YJC_KEY_COUNT];
static uint8_t s_diag_key_prev[YJC_KEY_COUNT];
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
static uint8_t s_diag_disp_color;
static uint8_t diag_cycle(uint8_t idx, uint8_t count, int dir)
{
    return (uint8_t)((idx + (uint8_t)count + (uint8_t)dir) % count);
}

void diag_test_rows_clear(void)
{
    memset(s_test_rows, 0, sizeof(s_test_rows));
    s_test_last_lbl = NULL;
    s_test_state_lbl = NULL;
}

static void diag_test_params_build(const char *l0, const char *v0, const char *l1, const char *v1, const char *l2,
                                   const char *v2, uint8_t sel, const char *last, bool tested)
{
    diag_test_rows_clear();
    s_test_rows[0] = ui_page_row_at(s_level2, 30, l0, v0, sel == 0u);
    ui_row_set_value_color(s_test_rows[0], UI_VALUE_EDIT);
    s_test_rows[1] = ui_page_row_at(s_level2, 64, l1, v1, sel == 1u);
    ui_row_set_value_color(s_test_rows[1], UI_VALUE_EDIT);
    s_test_rows[2] = ui_page_row_at(s_level2, 98, l2, v2, sel == 2u);
    ui_row_set_value_color(s_test_rows[2], UI_VALUE_EDIT);
    s_test_last_lbl = diag_value_label(s_level2, 142, "最近");
    lv_label_set_text(s_test_last_lbl, last[0] != '\0' ? last : "无");
    s_test_state_lbl = diag_value_label(s_level2, 172, "状态");
    lv_label_set_text(s_test_state_lbl, tested ? "已检测" : "未检测");
    lv_obj_set_style_text_color(s_test_state_lbl, ui_color(tested ? UI_VALUE_GUIDE : UI_VALUE_INFO), 0);
}

void diag_motor_test_build(void)
{
    char speed[8];
    char pulse[12];
    char count[8];
    lv_snprintf(speed, sizeof(speed), "%u%%", (unsigned)k_motor_speed_pct[s_motor_speed_idx]);
    lv_snprintf(pulse, sizeof(pulse), "%ums", (unsigned)k_motor_pulse_ms[s_motor_pulse_idx]);
    lv_snprintf(count, sizeof(count), "%u", (unsigned)k_test_count[s_motor_count_idx]);
    diag_test_params_build("速度", speed, "脉冲", pulse, "次数", count, s_motor_row_sel, s_motor_last, s_motor_tested);
}

void diag_speaker_test_build(void)
{
    char freq[12];
    char pulse[12];
    char count[8];
    lv_snprintf(freq, sizeof(freq), "%uHz", (unsigned)k_speaker_freq_hz[s_spk_freq_idx]);
    lv_snprintf(pulse, sizeof(pulse), "%ums", (unsigned)k_speaker_pulse_ms[s_spk_pulse_idx]);
    lv_snprintf(count, sizeof(count), "%u", (unsigned)k_test_count[s_spk_count_idx]);
    diag_test_params_build("频率", freq, "脉冲", pulse, "次数", count, s_spk_row_sel, s_spk_last, s_spk_tested);
}

void diag_test_refresh(bool motor)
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
    ui_row_set_value(s_test_rows[0], v0);
    ui_row_set_value(s_test_rows[1], v1);
    ui_row_set_value(s_test_rows[2], v2);
}

bool diag_test_key(uint8_t key_id, bool motor)
{
    uint8_t *sel = motor ? &s_motor_row_sel : &s_spk_row_sel;
    if (key_id == YJC_KEY_UP_ID || key_id == YJC_KEY_DOWN_ID) {
        uint8_t old_sel = *sel;
        *sel = diag_cycle(old_sel, DIAG_TEST_PARAM_ROWS, key_id == YJC_KEY_DOWN_ID ? 1 : -1);
        ui_row_set_selected(s_test_rows[old_sel], false);
        ui_row_set_selected(s_test_rows[*sel], true);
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
            lv_obj_set_style_text_color(s_test_state_lbl, ui_color(tested ? UI_VALUE_GUIDE : UI_VALUE_INFO), 0);
        }
        (void)err;
        return true;
    }
    if (key_id == YJC_KEY_B_ID) {
        diag_back_to_detail(0, false);
        diag_rebuild();
        return true;
    }
    return true;
}

static void diag_key_create(uint8_t idx, int x, int y, int w, int h, bool circle)
{
    lv_obj_t *box = ui_plain(s_level2, UI_COLOR_CARD, circle ? LV_RADIUS_CIRCLE : 6);
    lv_obj_set_size(box, w, h);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_style_border_width(box, 1, 0);
    lv_obj_set_style_border_color(box, ui_color(UI_COLOR_BORDER), 0);
    lv_obj_t *lbl = ui_text(box, k_diag_key_names[idx], UI_COLOR_TEXT2);
    lv_obj_center(lbl);
    s_diag_key_box[idx] = box;
    s_diag_key_lbl[idx] = lbl;
    s_diag_key_prev[idx] = 0xFFu;
}

void diag_keys_build(void)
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

void diag_keys_tick(void)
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

void diag_display_build(void)
{
    uint8_t idx = s_diag_disp_color < 6u ? s_diag_disp_color : 0u;
    bool bars = (idx == 5u);
    uint32_t bgc = bars ? UI_COLOR_BLACK : k_diag_disp_colors[idx];
    lv_obj_t *bg = ui_plain(s_level2, bgc, 0);
    lv_obj_set_size(bg, 240, 300);
    lv_obj_set_pos(bg, 0, 0);
    lv_obj_set_scrollable(bg, false);
    if (bars) {
        static const uint32_t bar_colors[7] = {0xFFFFFF, 0xFFFF00, 0x00FFFF, 0x00FF00, 0xFF00FF, 0xFF0000, 0x0000FF};
        for (int i = 0; i < 7; i++) {
            lv_obj_t *bar = ui_plain(bg, bar_colors[i], 0);
            lv_obj_set_size(bar, 35, 300);
            lv_obj_set_pos(bar, i * 35, 0);
        }
    }
    char txt[64];
    lv_snprintf(txt, sizeof(txt), "显示测试：%s  A 下一色  B 返回", k_diag_disp_names[idx]);
    if (bars) {
        lv_obj_t *strip = ui_plain(bg, UI_COLOR_BLACK, 0);
        lv_obj_set_size(strip, 240, 22);
        lv_obj_set_pos(strip, 0, 0);
        lv_obj_set_style_bg_opa(strip, LV_OPA_60, 0);
    }
    uint32_t tcol = (idx == 3u) ? UI_COLOR_BLACK : UI_COLOR_TEXT;
    lv_obj_t *lbl = ui_text(bg, txt, tcol);
    lv_obj_set_width(lbl, 230);
    lv_obj_set_style_text_align(lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(lbl, LV_ALIGN_TOP_MID, 0, 5);
}

void diag_test_reset(uint8_t dev)
{
    if (dev == DIAG_DEV_MOTOR) {
        s_motor_row_sel = 0;
    } else if (dev == DIAG_DEV_SPEAKER) {
        s_spk_row_sel = 0;
    } else if (dev == DIAG_DEV_DISPLAY) {
        s_diag_disp_color = 0;
    }
}

void diag_display_next(void)
{
    s_diag_disp_color = (uint8_t)((s_diag_disp_color + 1u) % 6u);
}
