#include "ui_internal.h"
static uint8_t s_set_view; /* 0 主 / 1 设备检测&校准 / 3 功能 / 4 关于 / 5 存储空间 / 6 复位确认 / 7 故障日志 */
static uint8_t s_set_sel;
static uint8_t s_set_back_sel; /* 返回系统设置主视图时恢复的焦点行 */
static lv_obj_t *s_set_rows[8];
static uint8_t s_set_count;
static lv_obj_t *s_about_scroll;
static uint8_t s_about_hold_key = 0xFFu;

#define ABOUT_SUPPORT_EMAIL "support@example.com" /* 占位，正式邮箱发布前替换 */
static void about_group(lv_obj_t *parent, int y, const char *title)
{
    lv_obj_t *l = ui_text(parent, title, UI_COLOR_TEXT2);
    lv_obj_set_pos(l, 12, y);
}

static lv_obj_t *about_row(lv_obj_t *parent, int y, const char *label, const char *value, bool sel)
{
    return ui_page_row_sized(parent, y, label, value, sel, 24);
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
    lv_obj_t *cap = ui_text(s_about_scroll, "扫码联系我们", UI_COLOR_TEXT2);
    lv_obj_set_width(cap, 240);
    lv_obj_set_style_text_align(cap, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(cap, 0, y);
    y += 22;
    /* 底部留白：滚到底时二维码与说明不被提示条遮挡 */
    lv_obj_t *pad = ui_plain(s_about_scroll, UI_COLOR_BG, 0);
    lv_obj_set_size(pad, 240, 24);
    lv_obj_set_pos(pad, 0, y);
    lv_obj_set_scrollable(pad, false);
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

const char *settings_hint(void)
{
    if (s_set_view == 0u) {
        return "↑↓ 选择  A 进入  B 返回";
    }
    if (s_set_view == 1u) {
        return diag_hint();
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

void settings_page_build(void)
{
    if (s_set_view == 1u) {
        diag_page_build();
        return;
    }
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

    /* 系统设置各级子页均显示面包屑 */
    const char *path = "/";
    if (s_set_view == 3u) {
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
    ui_navbar(s_level2, path);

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
        uint8_t cnt = fault_log_count();
        for (uint8_t i = 0; i < 7u && (int)cnt - 1 - (int)i >= 0; i++) {
            uint8_t idx = (uint8_t)((cnt + FAULT_LOG_CAP - 1u - i) % FAULT_LOG_CAP);
            lv_snprintf(labels[n++], 40, "%s", fault_log_at(idx));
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
            lv_obj_t *gl = ui_text(s_level2, groups[g], UI_COLOR_TEXT2);
            lv_obj_set_pos(gl, 12, grp_y[g]);
            for (uint8_t j = 0; j < row_cnt[g]; j++) {
                s_set_rows[idx] =
                    ui_page_row_sized(s_level2, row_y[g] + j * 26, labels[idx], values[idx], idx == s_set_sel, 24);
                ui_row_set_value_color(s_set_rows[idx], UI_VALUE_EDIT);
                idx++;
            }
        }
    } else {
        for (uint8_t i = 0; i < n; i++) {
            s_set_rows[i] = ui_page_row(s_level2, i, labels[i], values[i], selectable && i == s_set_sel, row_top);
            if (s_set_view == 0u) {
                ui_row_set_value_color(s_set_rows[i], UI_VALUE_ACTION);
            }
        }
    }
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

bool settings_page_key(uint8_t key_id)
{
    if (s_set_view == 1u) {
        return diag_page_key(key_id);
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
            ui_row_set_selected(s_set_rows[old_sel], false);
            ui_row_set_selected(s_set_rows[s_set_sel], true);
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
                diag_page_enter();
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
                ui_row_set_value(s_set_rows[0], s_backlight ? "开" : "关");
                break;
            case 1:
                ui_row_set_value(s_set_rows[1], s_bl_timeout_s == 0u ? "关" : (s_bl_timeout_s == 30u ? "30s" : "60s"));
                break;
            case 2:
                ui_row_set_value(s_set_rows[2], s_led_on ? "开" : "关");
                break;
            case 3:
                ui_row_set_value(s_set_rows[3], bri_names[s_led_bri < YJC_LED_BRI_COUNT ? s_led_bri : YJC_LED_BRI_MID]);
                break;
            case 4:
                ui_row_set_value(s_set_rows[4], s_muted ? "开" : "关");
                break;
            case 5:
                ui_row_set_value(s_set_rows[5], s_beep ? "开" : "关");
                break;
            case 6:
                ui_row_set_value(s_set_rows[6], s_newbie ? "开" : "关");
                break;
            default:
                ui_row_set_value(s_set_rows[7], s_debug_page ? "开" : "关");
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

void settings_page_tick(void)
{
    if (s_set_view == 1) {
        diag_page_tick();
    }
    if (s_set_view == 4) {
        about_tick();
    }
}

void settings_page_exit_diag(void)
{
    s_set_view = 0;
    s_set_sel = s_set_back_sel;
    settings_page_build();
}

static void settings_page_enter(void)
{
    s_set_view = 0;
    s_set_sel = 0;
    s_set_back_sel = 0;
    settings_page_build();
}

static void settings_page_leave(void)
{
    if (s_set_view == 1u) {
        diag_page_leave();
    }
    s_about_hold_key = 0xFFu;
}

static bool settings_modal_key(uint8_t key_id, int event_id)
{
    if (s_set_view == 1u) {
        return diag_modal_key(key_id, event_id);
    }
    if (s_set_view == 4u && (key_id == YJC_KEY_UP_ID || key_id == YJC_KEY_DOWN_ID)) {
        if (event_id == YJC_KEY_LONG) {
            s_about_hold_key = key_id;
            about_scroll_step(key_id, 16);
            return true;
        }
        if (event_id == YJC_KEY_UP) {
            if (s_about_hold_key == key_id) {
                s_about_hold_key = 0xFFu;
            }
            return true;
        }
    }
    return false;
}

const ui_page_ops_t settings_page_ops = {
    .enter = settings_page_enter,
    .on_key = settings_page_key,
    .on_tick = settings_page_tick,
    .hint = settings_hint,
    .leave = settings_page_leave,
    .modal_key = settings_modal_key,
};
