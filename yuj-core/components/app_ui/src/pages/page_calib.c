#include "ui_internal.h"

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

static lv_obj_t *s_cal_raw_lbl;
static uint8_t s_bat_digits[4];
static uint8_t s_bat_pos;
static uint8_t s_bat_step;
static int32_t s_bat_pending_q16;
static char s_bat_msg[24];
static uint8_t s_diag_mpu_cal_step;
static esp_err_t s_diag_mpu_cal_err = ESP_OK;
static int16_t s_diag_mpu_cal_result[3];
static uint8_t s_cal_step;
static uint8_t s_cal_axis;
static uint8_t s_cal_first_axis;
static uint8_t s_cal_axis_count;
static int16_t s_cal_ep_first;
static char s_cal_msg[24];
static bool s_cal_saved_ok;
static yjc_input_calib_snapshot_t s_cal_backup;
static uint32_t s_cal_last_ms;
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

static uint32_t calib_state_color(const char *text)
{
    if (strstr(text, "失败") != NULL || strstr(text, "无效") != NULL) {
        return UI_VALUE_ERROR;
    }
    return strcmp(text, "未保存") == 0 ? UI_VALUE_INFO : UI_VALUE_GUIDE;
}

static lv_obj_t *calib_op_row(int y, const char *text)
{
    lv_obj_t *row = ui_page_row_at(s_level2, y, "操作", text, false);
    ui_row_set_value_color(row, UI_VALUE_GUIDE);
    return row;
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

void diag_axis_cal_build(void)
{
    s_cal_raw_lbl = NULL;
    if (s_cal_step == DIAG_CAL_INTRO) {
        (void)ui_page_row_at(s_level2, 30, "方式",
                             diag_current_item() == DIAG_DEV_STICKS ? "回中零点 + 两端" : "两端行程", false);
        (void)calib_op_row(64, "A 开始 / B 取消");
    } else if (s_cal_step == DIAG_CAL_ZERO) {
        lv_obj_t *st = ui_page_row_at(s_level2, 30, "状态", "零点采集中", false);
        ui_row_set_value_color(st, UI_VALUE_GUIDE);
        lv_obj_t *tip_row = ui_page_row_at(s_level2, 64, "提示", "请松开摇杆回中", false);
        ui_row_set_value_color(tip_row, UI_VALUE_GUIDE);
        (void)calib_op_row(98, "B 取消");
    } else if (s_cal_step == DIAG_CAL_DONE) {
        lv_obj_t *res = ui_page_row_at(s_level2, 30, "结果", s_cal_saved_ok ? "已保存" : "保存失败", false);
        ui_row_set_value_color(res, s_cal_saved_ok ? UI_VALUE_GUIDE : UI_VALUE_ERROR);
        (void)calib_op_row(64, "B 返回");
    } else {
        bool second = (s_cal_step == DIAG_CAL_EP2_READY || s_cal_step == DIAG_CAL_EP2_SAMPLING);
        const char *tip;
        if (s_cal_step == DIAG_CAL_EP1_SAMPLING || s_cal_step == DIAG_CAL_EP2_SAMPLING) {
            tip = diag_current_item() == DIAG_DEV_STICKS ? "采样中 保持推到底" : "采样中 保持拧到底";
        } else if (s_cal_step == DIAG_CAL_RETRY) {
            tip = s_cal_msg;
        } else {
            tip = diag_axis_point_tip(s_cal_axis, second);
        }
        char axis[24];
        if (diag_current_item() == DIAG_DEV_KNOBS) {
            lv_snprintf(axis, sizeof(axis), "%s", k_diag_axis_names[s_cal_axis]);
        } else {
            lv_snprintf(axis, sizeof(axis), "%s %s", k_diag_devs[diag_current_item()].label,
                        k_diag_axis_names[s_cal_axis]);
        }
        (void)ui_page_row_at(s_level2, 30, "当前轴", axis, false);
        lv_obj_t *tip_row = ui_page_row_at(s_level2, 64, "提示", tip, false);
        ui_row_set_value_color(tip_row, calib_state_color(tip));
        s_cal_raw_lbl = diag_value_label(s_level2, 98, "当前原码");
        uint16_t raw[YJC_AXIS_COUNT] = {0};
        yjc_input_get_raw_axes(raw);
        char b[16];
        lv_snprintf(b, sizeof(b), "%u", (unsigned)raw[s_cal_axis]);
        lv_label_set_text(s_cal_raw_lbl, b);
        const char *op = "A 采样 / B 取消";
        if (s_cal_step == DIAG_CAL_EP1_SAMPLING || s_cal_step == DIAG_CAL_EP2_SAMPLING) {
            op = "B 取消";
        } else if (s_cal_step == DIAG_CAL_RETRY) {
            op = "A 重采 / B 取消";
        }
        (void)calib_op_row(132, op);
    }
}

static int bat_cal_target_mv(void);

void diag_bat_cal_build(void)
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
    (void)ui_page_row_at(s_level2, 30, "当前电压", cur, false);
    (void)ui_page_row_at(s_level2, 64, "当前系数", fac, false);
    if (s_bat_step == 0u) {
        lv_obj_t *trow = ui_page_row_at(s_level2, 98, "外部电压", tgtv, false);
        ui_row_set_value_color(trow, UI_VALUE_EDIT);
        lv_obj_t *st = ui_page_row_at(s_level2, 132, "状态", s_bat_msg, false);
        ui_row_set_value_color(st, calib_state_color(s_bat_msg));
        lv_obj_t *cs =
            ui_page_row_at(s_level2, 166, "校准状态", yjc_power_bat_cal_is_saved() ? "已校准" : "默认系数", false);
        ui_row_set_value_color(cs, yjc_power_bat_cal_is_saved() ? UI_VALUE_GUIDE : UI_VALUE_INFO);
        (void)calib_op_row(200, "A 预览 / B 取消");
    } else if (s_bat_step == 1u) {
        char raw[24];
        lv_snprintf(raw, sizeof(raw), "%d mV", bat_cal_target_mv());
        (void)ui_page_row_at(s_level2, 98, "目标电压", raw, false);
        (void)ui_page_row_at(s_level2, 132, "新系数", pending, false);
        lv_obj_t *st = ui_page_row_at(s_level2, 166, "状态", s_bat_msg, false);
        ui_row_set_value_color(st, calib_state_color(s_bat_msg));
        (void)calib_op_row(200, "A 保存 / B 取消");
    } else {
        char raw[24];
        lv_snprintf(raw, sizeof(raw), "%d mV", bat_cal_target_mv());
        (void)ui_page_row_at(s_level2, 98, "目标电压", raw, false);
        (void)ui_page_row_at(s_level2, 132, "新系数", fac, false);
        lv_obj_t *st = ui_page_row_at(s_level2, 166, "状态", s_bat_msg, false);
        ui_row_set_value_color(st, calib_state_color(s_bat_msg));
        (void)calib_op_row(200, "B 返回");
    }
}

void diag_mpu_cal_build(void)
{
    const char *st = "静置后按 A 采样";
    if (s_diag_mpu_cal_step == 0u) {
        st = (s_diag_mpu_cal_err == ESP_OK) ? "静置后按 A 采样" : "采样失败";
    } else if (s_diag_mpu_cal_step == 1u) {
        st = (s_diag_mpu_cal_err == ESP_OK) ? "待保存" : "保存失败";
    } else {
        st = "已保存";
    }
    lv_obj_t *st_row = ui_page_row_at(s_level2, 30, "状态", st, false);
    ui_row_set_value_color(st_row, calib_state_color(st));
    for (int i = 0; i < 3; i++) {
        char lb[16];
        char val[16];
        lv_snprintf(lb, sizeof(lb), "零偏 %c", 'X' + i);
        if (s_diag_mpu_cal_step >= 1u) {
            lv_snprintf(val, sizeof(val), "%d", s_diag_mpu_cal_result[i]);
        } else {
            lv_snprintf(val, sizeof(val), "--");
        }
        (void)ui_page_row_at(s_level2, 64 + i * 34, lb, val, false);
    }
    const char *op =
        (s_diag_mpu_cal_step == 0u) ? "A 采样" : (s_diag_mpu_cal_step == 1u ? "A 保存 / B 取消" : "B 返回");
    (void)calib_op_row(166, op);
}

void diag_bat_cal_init(void)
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

bool calib_key(uint8_t key_id, uint8_t state)
{
    if (state == DIAG_STATE_AXIS_CAL) {
        if (key_id == YJC_KEY_A_ID) {
            if (s_cal_step == DIAG_CAL_INTRO) {
                yjc_input_calib_get_all(&s_cal_backup);
                s_cal_msg[0] = '\0';
                if (diag_current_item() == DIAG_DEV_STICKS) {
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
            }
            return true; /* DONE 仅 B 返回，A 无动作 */
        }
        if (key_id == YJC_KEY_B_ID) {
            if (s_cal_step == DIAG_CAL_DONE) {
                diag_back_to_detail(1, true);
            } else {
                diag_axis_cal_cancel();
                diag_back_to_detail(1, false);
            }
            diag_rebuild();
        }
        return true;
    }
    if (state == DIAG_STATE_BAT_CAL) {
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
                diag_back_to_detail(1, false);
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
                diag_back_to_detail(1, false);
                diag_rebuild();
            }
            return true;
        }
        if (s_bat_step == 2u && key_id == YJC_KEY_B_ID) {
            diag_back_to_detail(1, true);
            diag_rebuild();
        }
        return true;
    }
    if (state == DIAG_STATE_MPU_CAL) {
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
            }
            return true; /* DONE 仅 B 返回，A 无动作 */
        }
        if (key_id == YJC_KEY_B_ID) {
            diag_back_to_detail(1, false);
            if (s_diag_mpu_cal_step == 2u) {
                diag_probe_all();
            }
            diag_rebuild();
        }
        return true;
    }
    return true;
}

void calib_tick(uint32_t ms)
{
    if (s_cal_step == DIAG_CAL_ZERO && yjc_input_calib_zero_done()) {
        s_cal_axis = s_cal_first_axis;
        s_cal_step = DIAG_CAL_EP1_READY;
        diag_rebuild();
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
            diag_rebuild();
        }
    } else if (s_cal_raw_lbl != NULL && ms - s_cal_last_ms >= 150u) {
        s_cal_last_ms = ms;
        uint16_t raw[YJC_AXIS_COUNT] = {0};
        yjc_input_get_raw_axes(raw);
        char b[16];
        lv_snprintf(b, sizeof(b), "%u", (unsigned)raw[s_cal_axis]);
        ui_text_update(s_cal_raw_lbl, b);
    }
}

uint8_t calib_enter(uint8_t dev)
{
    s_cal_step = DIAG_CAL_INTRO;
    s_cal_saved_ok = false;
    s_cal_msg[0] = '\0';
    if (dev == DIAG_DEV_STICKS) {
        s_cal_first_axis = 0;
        s_cal_axis_count = 4;
        return DIAG_STATE_AXIS_CAL;
    }
    if (dev == DIAG_DEV_KNOBS) {
        s_cal_first_axis = YJC_AXIS_KNOB_L;
        s_cal_axis_count = 2;
        return DIAG_STATE_AXIS_CAL;
    }
    if (dev == DIAG_DEV_BATTERY) {
        diag_bat_cal_init();
        return DIAG_STATE_BAT_CAL;
    }
    if (dev == DIAG_DEV_MPU) {
        s_diag_mpu_cal_step = 0;
        s_diag_mpu_cal_err = ESP_OK;
        memset(s_diag_mpu_cal_result, 0, sizeof(s_diag_mpu_cal_result));
        return DIAG_STATE_MPU_CAL;
    }
    return DIAG_STATE_DETAIL;
}

void calib_cancel(void)
{
    diag_axis_cal_cancel();
}

const char *calib_hint(uint8_t state, uint8_t dev)
{
    if (state == DIAG_STATE_AXIS_CAL) {
        if (s_cal_step == DIAG_CAL_INTRO) {
            return "A 开始  B 取消";
        }
        if (s_cal_step == DIAG_CAL_ZERO) {
            return "零点采集中...";
        }
        if (s_cal_step == DIAG_CAL_EP1_READY || s_cal_step == DIAG_CAL_EP2_READY) {
            return dev == DIAG_DEV_STICKS ? "推到底按 A 采样  B 取消" : "拧到底按 A 采样  B 取消";
        }
        if (s_cal_step == DIAG_CAL_EP1_SAMPLING || s_cal_step == DIAG_CAL_EP2_SAMPLING) {
            return dev == DIAG_DEV_STICKS ? "采样中 保持推到底" : "采样中 保持拧到底";
        }
        if (s_cal_step == DIAG_CAL_RETRY) {
            return "A 重采当前轴  B 取消";
        }
        return "B 返回";
    }
    if (state == DIAG_STATE_BAT_CAL) {
        if (s_bat_step == 0u) {
            return "←→ 选位 ↑↓ 调值 A 预览 B 取消";
        }
        if (s_bat_step == 1u) {
            return "A 保存  B 取消";
        }
        return "B 返回";
    }
    if (state == DIAG_STATE_MPU_CAL) {
        if (s_diag_mpu_cal_step == 0u) {
            return "静置后按 A 采样  B 取消";
        }
        if (s_diag_mpu_cal_step == 1u) {
            return "A 保存  B 取消";
        }
        return "B 返回";
    }
    return "B 返回";
}
