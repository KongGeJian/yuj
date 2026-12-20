#include "ui_pages.h"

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
#include "svc_link.h"
#include "esp_system.h"
#include "nvs.h"
#include "svc_storage.h"
#include "yuj_version.h"
#include "hal_io.h"
#include "esp_timer.h"
#include "assets/icons_gen.h"

typedef enum { MODE_MAIN_A = 0, MODE_MAIN_B, MODE_MENU, MODE_LEVEL2 } ui_mode_t;

#define MENU_PAGES 5
static const char *k_menu_titles[MENU_PAGES] = {"模型管理", "游戏大厅", "模拟手柄", "网络信息", "系统设置"};

static ui_mode_t s_mode = MODE_MAIN_A;
static uint8_t s_menu_page;
static uint8_t s_level2_page;
static uint8_t s_model_view; /* 0 主 / 1 列表 / 2 模板 / 3 设置 */
static uint8_t s_model_sel;
static uint8_t s_edit_field; /* 0 源/1 反向/2 EXPO/3 min/4 max/5 微调 */
static lv_obj_t *s_l2_rows[8];
static uint8_t s_l2_row_count;
static lv_obj_t *s_l2_hdr;

static void settings_page_build(void);
static bool settings_page_key(uint8_t key_id);
static void settings_page_tick(void);
static void model_page_build(void);

/* 系统设置页 */
static uint8_t s_set_view; /* 0 主 / 1 校准 / 2 绑定 / 3 显示 / 4 信息 / 5 关于 / 6 复位确认 / 7 调试 */
static uint8_t s_set_sel;
static lv_obj_t *s_set_rows[8];
static lv_obj_t *s_set_labels[8];
static uint8_t s_set_count;
static uint8_t s_cal_step;
static uint8_t s_cal_axis;
static bool s_newbie;
static bool s_muted;
static bool s_beep;
static uint32_t s_refresh_s;
static uint16_t s_bl_timeout_s; /* 0=关 */
static int64_t s_last_activity_us;
static char s_log[6][40];
static uint8_t s_log_n;

static ui_statusbar_t s_sb;
static lv_obj_t *s_page_area;
static lv_obj_t *s_main_a;
static lv_obj_t *s_main_b;
static lv_obj_t *s_menu;
static lv_obj_t *s_level2;
static ui_indicators_t s_ind;

/* A 页控件 */
static lv_obj_t *s_lev_cell[4][3];
static lv_obj_t *s_knob_arc[2];
static lv_obj_t *s_knob_lbl[2];
static lv_obj_t *s_stick_dot[2];
static lv_obj_t *s_model_lbl;
static lv_obj_t *s_link_lbl;
static lv_obj_t *s_model_img;

/* B 页控件 */
static lv_obj_t *s_lq_arc[2];
static lv_obj_t *s_lq_lbl[2];
static lv_obj_t *s_v_lbl;
static lv_obj_t *s_ch_bar[12];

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

static lv_obj_t *title(lv_obj_t *parent, const char *s)
{
    lv_obj_t *l = text(parent, s, UI_COLOR_TEXT);
    lv_obj_set_style_text_font(l, UI_FONT_TITLE, 0);
    return l;
}

static void main_a_build(lv_obj_t *parent)
{
    s_main_a = lv_obj_create(parent);
    lv_obj_remove_style_all(s_main_a);
    lv_obj_set_size(s_main_a, 240, 300);
    lv_obj_set_pos(s_main_a, 0, 0);
    lv_obj_set_style_bg_color(s_main_a, ui_color(UI_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(s_main_a, LV_OPA_COVER, 0);

    /* 拨杆 4 列 × 3 格 */
    for (int i = 0; i < 4; i++) {
        lv_obj_t *track = plain(s_main_a, UI_COLOR_BORDER, 8);
        lv_obj_set_size(track, 18, 44);
        lv_obj_set_pos(track, 24 + i * 40 + (i >= 2 ? 44 : 0), 8);
        for (int p = 0; p < 3; p++) {
            s_lev_cell[i][p] = plain(track, UI_COLOR_BORDER, 4);
            lv_obj_set_size(s_lev_cell[i][p], 12, 8);
            lv_obj_set_pos(s_lev_cell[i][p], 3, 4 + p * 15);
        }
    }

    /* 旋钮 */
    for (int i = 0; i < 2; i++) {
        s_knob_arc[i] = lv_arc_create(s_main_a);
        lv_obj_set_size(s_knob_arc[i], 42, 42);
        lv_obj_set_pos(s_knob_arc[i], i == 0 ? 16 : 182, 70);
        lv_arc_set_range(s_knob_arc[i], 0, 100);
        lv_arc_set_bg_angles(s_knob_arc[i], 135, 405);
        lv_obj_set_style_arc_width(s_knob_arc[i], 3, LV_PART_MAIN);
        lv_obj_set_style_arc_color(s_knob_arc[i], ui_color(UI_COLOR_ACCENT), LV_PART_INDICATOR);
        s_knob_lbl[i] = text(s_main_a, "0", UI_COLOR_TEXT2);
        lv_obj_set_pos(s_knob_lbl[i], i == 0 ? 26 : 192, 118);
    }

    /* 模型头像（模板图标 64，按当前模型模板取） */
    s_model_img = lv_image_create(s_main_a);
    lv_image_set_src(s_model_img, ui_icon_tpl(yjc_model_current()->tpl, true));
    lv_obj_set_pos(s_model_img, 88, 52);
    lv_obj_set_style_bg_opa(s_model_img, LV_OPA_TRANSP, 0);

    /* 模型与链路摘要 */
    s_model_lbl = text(s_main_a, "轮式车 车01", UI_COLOR_TEXT);
    lv_obj_set_pos(s_model_lbl, 66, 118);
    s_link_lbl = text(s_main_a, "在线 --", UI_COLOR_GREEN);
    lv_obj_set_pos(s_link_lbl, 72, 134);

    /* 摇杆：方形框（摇杆 XY 实际行程约 ±800，方形更贴合两轴范围） */
    for (int i = 0; i < 2; i++) {
        lv_obj_t *ring = plain(s_main_a, UI_COLOR_BG, 4);
        lv_obj_set_size(ring, 64, 64);
        lv_obj_set_pos(ring, i == 0 ? 32 : 144, 190);
        lv_obj_set_style_border_width(ring, 2, 0);
        lv_obj_set_style_border_color(ring, ui_color(UI_COLOR_TEXT2), 0);
        lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
        s_stick_dot[i] = plain(s_main_a, UI_COLOR_ACCENT, 50);
        lv_obj_set_size(s_stick_dot[i], 8, 8);
        lv_obj_set_pos(s_stick_dot[i], (i == 0 ? 32 : 144) + 28, 190 + 28);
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

    for (int i = 0; i < 2; i++) {
        s_lq_arc[i] = lv_arc_create(s_main_b);
        lv_obj_set_size(s_lq_arc[i], 70, 70);
        lv_obj_set_pos(s_lq_arc[i], 36 + i * 94, 14);
        lv_arc_set_range(s_lq_arc[i], 0, 100);
        lv_arc_set_bg_angles(s_lq_arc[i], 135, 405);
        lv_obj_set_style_arc_width(s_lq_arc[i], 5, LV_PART_MAIN);
        lv_obj_set_style_arc_color(s_lq_arc[i], ui_color(UI_COLOR_GREEN), LV_PART_INDICATOR);
        s_lq_lbl[i] = text(s_main_b, i == 0 ? "DN" : "UP", UI_COLOR_TEXT);
        lv_obj_set_pos(s_lq_lbl[i], 54 + i * 94, 38);
    }
    s_v_lbl = text(s_main_b, "TX --  RX --", UI_COLOR_TEXT);
    lv_obj_set_pos(s_v_lbl, 12, 96);

    for (int i = 0; i < 12; i++) {
        lv_obj_t *bar = lv_bar_create(s_main_b);
        lv_obj_set_size(bar, 80, 6);
        lv_obj_set_pos(bar, 12 + (i / 6) * 114, 120 + (i % 6) * 20);
        lv_bar_set_range(bar, 1000, 2000);
        lv_bar_set_value(bar, 1500, LV_ANIM_OFF);
        lv_obj_set_style_bg_color(bar, ui_color(UI_COLOR_BORDER), LV_PART_MAIN);
        lv_obj_set_style_bg_color(bar, ui_color(UI_COLOR_ACCENT), LV_PART_INDICATOR);
        s_ch_bar[i] = bar;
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
    lv_obj_set_pos(s_ind.box, 90, 200);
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

    const char *hdr = "模型管理";
    if (s_model_view == 1) {
        hdr = "模型列表";
    } else if (s_model_view == 2) {
        hdr = "新建模型";
    } else if (s_model_view == 3) {
        hdr = "模型设置";
    }
    s_l2_hdr = title(s_level2, hdr);
    lv_obj_set_pos(s_l2_hdr, 12, 6);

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
    } else if (s_model_view == 2) {
        for (uint8_t t = 0; t < YJC_TPL_COUNT && n < 8; t++) {
            lv_snprintf(labels[n++], 32, "%s", yjc_model_template_name(t));
        }
    } else {
        const yjc_model_t *m = yjc_model_current();
        for (uint8_t ch = 0; ch < YJC_MODEL_CHANNELS && n < 8; ch++) {
            lv_snprintf(labels[n++], 32, "CH%u S%u I%d E%u %u-%u T%d F%u", ch + 1u, m->source[ch], m->invert[ch],
                        m->expo[ch], m->min_us[ch], m->max_us[ch], m->trim[ch], m->failsafe_us[ch]);
        }
    }
    s_l2_row_count = n;
    if (s_model_sel >= n) {
        s_model_sel = 0;
    }
    for (uint8_t i = 0; i < n; i++) {
        lv_obj_t *row = plain(s_level2, i == s_model_sel ? UI_COLOR_SEL : UI_COLOR_CARD, UI_RADIUS_ROW);
        if (s_model_view == 3) {
            lv_obj_set_size(row, 216, 20);
            lv_obj_set_pos(row, 12, 28 + i * 22);
        } else if (s_model_view == 1 || s_model_view == 2) {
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
        model_page_build();
        return;
    }
    if (page == 4) {
        s_set_view = 0;
        s_set_sel = 0;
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

    char tbuf[24];
    lv_snprintf(tbuf, sizeof(tbuf), "%s", k_menu_titles[page]);
    lv_obj_t *t = title(s_level2, tbuf);
    lv_obj_set_pos(t, 12, 6);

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
        lv_obj_set_pos(row, 12, 34 + i * 42);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_border_color(row, ui_color(UI_COLOR_BORDER), 0);
        lv_obj_t *rl = text(row, label, UI_COLOR_TEXT);
        lv_obj_align(rl, LV_ALIGN_LEFT_MID, 8, 0);
        lv_obj_t *arrow = text(row, ">", UI_COLOR_TEXT2);
        lv_obj_align(arrow, LV_ALIGN_RIGHT_MID, -8, 0);
    }
}

/* 模型管理页按键；返回 true 表示已处理 */
static bool model_page_key(uint8_t key_id)
{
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
    if (s_model_view == 3) {
        yjc_model_t *m = yjc_model_edit(yjc_model_current_index());
        if (m == NULL) {
            return true;
        }
        if (key_id == YJC_KEY_UP_ID || key_id == YJC_KEY_DOWN_ID) {
            if (key_id == YJC_KEY_DOWN_ID) {
                s_model_sel = (uint8_t)((s_model_sel + 1u) % YJC_MODEL_CHANNELS);
            } else {
                s_model_sel = (uint8_t)((s_model_sel + YJC_MODEL_CHANNELS - 1u) % YJC_MODEL_CHANNELS);
            }
            model_page_build();
            return true;
        }
        if (key_id == YJC_KEY_LEFT_ID || key_id == YJC_KEY_RIGHT_ID) {
            int dir = (key_id == YJC_KEY_RIGHT_ID) ? 1 : -1;
            uint8_t ch = s_model_sel;
            switch (s_edit_field) {
            case 0:
                m->source[ch] = (uint8_t)((m->source[ch] + 12 + dir) % 12);
                break;
            case 1:
                m->invert[ch] = m->invert[ch] ? 0 : 1;
                break;
            case 2:
                m->expo[ch] = (uint16_t)((int)m->expo[ch] + dir * 100 < 0 ? 0 : (m->expo[ch] + dir * 100));
                if (m->expo[ch] > 1000u) {
                    m->expo[ch] = 1000u;
                }
                break;
            case 3:
                m->min_us[ch] = (uint16_t)((int)m->min_us[ch] + dir * 50);
                if (m->min_us[ch] < 1000u)
                    m->min_us[ch] = 1000u;
                if (m->min_us[ch] >= m->max_us[ch])
                    m->min_us[ch] = m->max_us[ch] - 50u;
                break;
            case 4:
                m->max_us[ch] = (uint16_t)((int)m->max_us[ch] + dir * 50);
                if (m->max_us[ch] > 2000u)
                    m->max_us[ch] = 2000u;
                if (m->max_us[ch] <= m->min_us[ch])
                    m->max_us[ch] = m->min_us[ch] + 50u;
                break;
            case 5:
                m->trim[ch] = (int16_t)((int)m->trim[ch] + dir * 5);
                if (m->trim[ch] > 100)
                    m->trim[ch] = 100;
                if (m->trim[ch] < -100)
                    m->trim[ch] = -100;
                break;
            default:
                m->failsafe_us[ch] = (uint16_t)((int)m->failsafe_us[ch] + dir * 50);
                if (m->failsafe_us[ch] < 1000u)
                    m->failsafe_us[ch] = 1000u;
                if (m->failsafe_us[ch] > 2000u)
                    m->failsafe_us[ch] = 2000u;
                break;
            }
            model_page_build();
            return true;
        }
        if (key_id == YJC_KEY_A_ID) {
            s_edit_field = (uint8_t)((s_edit_field + 1u) % 7u);
            model_page_build();
            return true;
        }
        if (key_id == YJC_KEY_VIEW_ID) {
            (void)yjc_model_save();
            s_model_view = 0;
            s_model_sel = 0;
            model_page_build();
            return true;
        }
        return true;
    }

    if (key_id == YJC_KEY_A_ID) {
        if (s_model_view == 0) {
            if (s_model_sel == 1) {
                s_model_view = 1;
            } else if (s_model_sel == 2) {
                s_model_view = 2;
            } else if (s_model_sel == 3) {
                s_model_view = 3;
                s_edit_field = 0;
            } else {
                return true;
            }
            s_model_sel = 0;
            model_page_build();
        } else if (s_model_view == 1) {
            (void)yjc_model_select(s_model_sel);
            s_model_view = 0;
            s_model_sel = 0;
            model_page_build();
        } else if (s_model_view == 2) {
            uint8_t idx = 0;
            (void)yjc_model_create((uint8_t)s_model_sel, NULL, &idx);
            (void)yjc_model_select(idx);
            s_model_view = 1;
            s_model_sel = idx < 8 ? idx : 0;
            model_page_build();
        }
        return true;
    }
    if (s_model_view == 1 && (key_id == YJC_KEY_X_ID || key_id == YJC_KEY_Y_ID)) {
        if (key_id == YJC_KEY_X_ID) {
            (void)yjc_model_delete(s_model_sel);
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
    if (key_id == YJC_KEY_VIEW_ID) {
        if (s_model_view != 0) {
            s_model_view = 0;
            s_model_sel = 0;
            model_page_build();
            return true;
        }
        return false; /* 主视图：交给外层返回菜单 */
    }
    return true;
}

static lv_obj_t *page_row(lv_obj_t *parent, uint8_t idx, const char *label, bool sel)
{
    lv_obj_t *row = plain(parent, sel ? UI_COLOR_SEL : UI_COLOR_CARD, UI_RADIUS_ROW);
    lv_obj_set_size(row, 216, 30);
    lv_obj_set_pos(row, 12, 30 + idx * 34);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_border_color(row, ui_color(UI_COLOR_BORDER), 0);
    lv_obj_t *rl = text(row, label, UI_COLOR_TEXT);
    lv_obj_align(rl, LV_ALIGN_LEFT_MID, 8, 0);
    return row;
}

static void log_add(const char *what)
{
    uint8_t slot = (uint8_t)(s_log_n % 6u);
    lv_snprintf(s_log[slot], sizeof(s_log[slot]), "%s", what);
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

    const char *hdr = "系统设置";
    if (s_set_view == 1) {
        hdr = "校准";
    } else if (s_set_view == 2) {
        hdr = "绑定管理";
    } else if (s_set_view == 3) {
        hdr = "显示设置";
    } else if (s_set_view == 4) {
        hdr = "系统信息";
    } else if (s_set_view == 5) {
        hdr = "关于";
    } else if (s_set_view == 6) {
        hdr = "恢复出厂";
    } else if (s_set_view == 7) {
        hdr = "调试日志";
    }
    lv_obj_t *t = title(s_level2, hdr);
    lv_obj_set_pos(t, 12, 4);

    char labels[8][40];
    uint8_t n = 0;
    if (s_set_view == 0) {
        lv_snprintf(labels[n++], 40, "校准");
        lv_snprintf(labels[n++], 40, "绑定管理");
        lv_snprintf(labels[n++], 40, "显示设置");
        lv_snprintf(labels[n++], 40, "新手友好: %s", s_newbie ? "开" : "关");
        lv_snprintf(labels[n++], 40, "系统信息");
        lv_snprintf(labels[n++], 40, "调试日志");
        lv_snprintf(labels[n++], 40, "恢复出厂");
        lv_snprintf(labels[n++], 40, "关于");
    } else if (s_set_view == 1) {
        if (s_cal_step == 0) {
            lv_snprintf(labels[n++], 40, "摇杆/旋钮校准");
            lv_snprintf(labels[n++], 40, "A 开始  View 取消");
        } else if (s_cal_step == 1) {
            lv_snprintf(labels[n++], 40, "请松开摇杆 采集中...");
        } else if (s_cal_step >= 2 && s_cal_step <= 7) {
            lv_snprintf(labels[n++], 40, "轴%u 推满行程", s_cal_axis + 1u);
            lv_snprintf(labels[n++], 40, "按 A 记录  View 取消");
        } else {
            lv_snprintf(labels[n++], 40, "校准已保存");
            lv_snprintf(labels[n++], 40, "A 返回");
        }
    } else if (s_set_view == 2) {
        yjc_link_status_t lk;
        (void)yjc_link_status(&lk);
        static const char *bn[5] = {"空闲", "进行中", "成功", "超时", "错误"};
        lv_snprintf(labels[n++], 40, "状态: %s", bn[lk.bind < 5 ? lk.bind : 0]);
        lv_snprintf(labels[n++], 40, "已保存: %s", lk.bind_stored ? "是" : "否");
        lv_snprintf(labels[n++], 40, "A 发起绑定  View 返回");
    } else if (s_set_view == 3) {
        lv_snprintf(labels[n++], 40, "背光: A 切换开关");
        lv_snprintf(labels[n++], 40, "提示常驻: %s (A)", s_newbie ? "开" : "关");
        lv_snprintf(labels[n++], 40, "震动静音: %s (A)", s_muted ? "开" : "关");
        lv_snprintf(labels[n++], 40, "按键音: %s (A)", s_beep ? "开" : "关");
        if (s_bl_timeout_s == 0u) {
            lv_snprintf(labels[n++], 40, "背光超时: 关 (A)");
        } else {
            lv_snprintf(labels[n++], 40, "背光超时: %us (A)", s_bl_timeout_s);
        }
        lv_snprintf(labels[n++], 40, "View 返回");
    } else if (s_set_view == 4) {
        yjc_link_status_t lk;
        yjc_power_snapshot_t pw;
        (void)yjc_link_status(&lk);
        (void)yjc_power_snapshot(&pw);
        lv_snprintf(labels[n++], 40, "固件: v0.1.0");
        lv_snprintf(labels[n++], 40, "协议: v%u", (unsigned)YJ_PROTOCOL_VERSION);
        lv_snprintf(labels[n++], 40, "电量: %u%% %umV", pw.level, pw.mv);
        lv_snprintf(labels[n++], 40, "链路: tx%lu rx%lu", (unsigned long)lk.tx, (unsigned long)lk.rx);
        lv_snprintf(labels[n++], 40, "LQ: %u/%u %s", lk.lq_down, lk.lq_up, lk.up ? "在线" : "搜索");
        lv_snprintf(labels[n++], 40, "模型: %u", yjc_model_count());
    } else if (s_set_view == 5) {
        lv_snprintf(labels[n++], 40, "YUJ 遥控终端");
        lv_snprintf(labels[n++], 40, "ESP32-S3 / LVGL 9.6");
        lv_snprintf(labels[n++], 40, "个人 DIY 项目");
    } else if (s_set_view == 6) {
        lv_snprintf(labels[n++], 40, "清模型/绑定/校准?");
        lv_snprintf(labels[n++], 40, "A 确认  View 取消");
    } else {
        yjc_input_snapshot_t in;
        yjc_link_status_t lk;
        (void)yjc_link_status(&lk);
        if (yjc_input_snapshot(&in)) {
            lv_snprintf(labels[n++], 40, "AX %d %d %d %d", in.axes[0], in.axes[1], in.axes[2], in.axes[3]);
            lv_snprintf(labels[n++], 40, "SW %d%d%d%d", in.switches[0], in.switches[1], in.switches[2], in.switches[3]);
        }
        lv_snprintf(labels[n++], 40, "LK tx%lu rx%lu ch%u", (unsigned long)lk.tx, (unsigned long)lk.rx, lk.channel);
        for (uint8_t i = 0; i < 2 && (int)(s_log_n)-1 - (int)i >= 0; i++) {
            int idx = (int)((s_log_n + 6u - 1u - i) % 6u);
            lv_snprintf(labels[n++], 40, "%s", s_log[idx]);
        }
    }
    s_set_count = n;
    if (s_set_sel >= n) {
        s_set_sel = 0;
    }
    for (uint8_t i = 0; i < n; i++) {
        s_set_rows[i] = page_row(s_level2, i, labels[i], i == s_set_sel);
        s_set_labels[i] = lv_obj_get_child(s_set_rows[i], 0);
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
            if (s_set_sel == 0) {
                s_set_view = 1;
                s_cal_step = 0;
            } else if (s_set_sel == 1) {
                s_set_view = 2;
            } else if (s_set_sel == 2) {
                s_set_view = 3;
            } else if (s_set_sel == 3) {
                s_newbie = !s_newbie;
                ui_hint_set_persistent(s_newbie);
                cfg_set_u8("newbie", s_newbie ? 1u : 0u);
            } else if (s_set_sel == 4) {
                s_set_view = 4;
            } else if (s_set_sel == 5) {
                s_set_view = 7;
            } else if (s_set_sel == 6) {
                s_set_view = 6;
            } else if (s_set_sel == 7) {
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
                    (void)yjc_input_calib_save();
                    s_cal_step = 8;
                } else {
                    yjc_input_calib_begin_range(s_cal_axis);
                }
            } else if (s_cal_step == 8) {
                s_set_view = 0;
                s_set_sel = 0;
            }
            settings_page_build();
        } else if (s_set_view == 2) {
            (void)yjc_link_bind_start();
            settings_page_build();
        } else if (s_set_view == 3) {
            static bool bl = true;
            if (s_set_sel == 0) {
                bl = !bl;
                (void)io_backlight_set(bl);
            } else if (s_set_sel == 1) {
                s_newbie = !s_newbie;
                ui_hint_set_persistent(s_newbie);
                cfg_set_u8("newbie", s_newbie ? 1u : 0u);
            } else if (s_set_sel == 2) {
                s_muted = !s_muted;
                yjc_feedback_set_mute(s_muted);
                cfg_set_u8("mute", s_muted ? 1u : 0u);
            } else if (s_set_sel == 3) {
                s_beep = !s_beep;
                yjc_feedback_set_key_beep(s_beep);
                cfg_set_u8("beep", s_beep ? 1u : 0u);
            } else if (s_set_sel == 4) {
                s_bl_timeout_s = (s_bl_timeout_s == 0u) ? 30u : ((s_bl_timeout_s == 30u) ? 60u : 0u);
                cfg_set_u8("blto", s_bl_timeout_s == 0u ? 0u : (s_bl_timeout_s == 30u ? 30u : 60u));
            }
            settings_page_build();
        } else if (s_set_view == 6) {
            factory_reset();
        }
        return true;
    }
    if (key_id == YJC_KEY_VIEW_ID) {
        if (s_set_view != 0) {
            if (s_set_view == 1 && s_cal_step >= 2 && s_cal_step <= 7) {
                yjc_input_calib_end_range(s_cal_axis, NULL, NULL);
            }
            s_set_view = 0;
            s_set_sel = 0;
            settings_page_build();
            return true;
        }
        return false;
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
    if (m != MODE_MAIN_A) {
        lv_obj_set_hidden(s_main_a, true);
    } else {
        lv_obj_set_hidden(s_main_a, false);
    }
    if (m == MODE_MAIN_B) {
        lv_obj_set_hidden(s_main_b, false);
    } else {
        lv_obj_set_hidden(s_main_b, true);
    }
    if (m == MODE_MENU) {
        lv_obj_set_hidden(s_menu, false);
    } else {
        lv_obj_set_hidden(s_menu, true);
    }
    if (m != MODE_LEVEL2 && s_level2 != NULL) {
        lv_obj_set_hidden(s_level2, true);
    } else if (m == MODE_LEVEL2 && s_level2 != NULL) {
        lv_obj_set_hidden(s_level2, false);
    }
    /* 切换页面整屏重绘（含状态栏/提示条），不留上一页残留 */
    lv_obj_invalidate(lv_screen_active());
}

static void on_log_event(void *arg, esp_event_base_t base, int32_t event_id, void *data)
{
    (void)arg;
    (void)data;
    if (base == YJC_EVENT_LINK) {
        log_add(event_id == YJC_LINK_DOWN ? "事件: 链路断开"
                                          : (event_id == YJC_BIND_OK ? "事件: 绑定成功" : "事件: 绑定超时"));
    } else if (base == YJC_EVENT_POWER) {
        if (event_id == YJC_BATT_LOW) {
            log_add("事件: 电池低");
        } else if (event_id == YJC_BATT_CRITICAL) {
            log_add("事件: 电池严重低");
        }
    } else if (base == YJC_EVENT_INPUT && event_id == YJC_INPUT_FAULT) {
        log_add("事件: 输入故障");
    }
}

void ui_pages_init(void)
{
    s_newbie = cfg_get_u8("newbie", 0u) != 0u;
    s_muted = cfg_get_u8("mute", 0u) != 0u;
    s_beep = cfg_get_u8("beep", 1u) != 0u;
    s_bl_timeout_s = cfg_get_u8("blto", 0u);
    s_last_activity_us = esp_timer_get_time();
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
    menu_build(s_page_area);

    ui_hint_create(scr);
    show_mode(MODE_MAIN_A);
    menu_show_page(0);
    ui_hint_show("Menu 菜单    View 详情");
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
            /* 快照语义：+1 = 上、0 = 中、-1 = 下；格子 p=0 在顶部 → pos = 1 - sw */
            int pos = 1 - in.switches[i];
            for (int p = 0; p < 3; p++) {
                lv_color_t want = ui_color(p == pos ? UI_COLOR_ACCENT : UI_COLOR_BORDER);
                if (!lv_color_eq(lv_obj_get_style_bg_color(s_lev_cell[i][p], 0), want)) {
                    lv_obj_set_style_bg_color(s_lev_cell[i][p], want, 0);
                }
            }
        }
        for (int i = 0; i < 2; i++) {
            /* 旋钮 0..1000 → 0..100（四舍五入，端点抖动不会在 99/100 间跳） */
            int v = (in.axes[YJC_AXIS_KNOB_L + i] + 5) / 10;
            if (lv_arc_get_value(s_knob_arc[i]) != v) {
                lv_arc_set_value(s_knob_arc[i], v);
            }
            char b[8];
            lv_snprintf(b, sizeof(b), "%d", v);
            text_update(s_knob_lbl[i], b);
        }
        int x0 = in.axes[0] * 24 / 1000;
        int y0 = -in.axes[1] * 24 / 1000; /* 轴 Y 上正下负，屏幕坐标向下为正 */
        int x1 = in.axes[2] * 24 / 1000;
        int y1 = -in.axes[3] * 24 / 1000;
        int nx[2] = {32 + 28 + x0, 144 + 28 + x1};
        int ny[2] = {190 + 28 + y0, 190 + 28 + y1};
        for (int i = 0; i < 2; i++) {
            if (lv_obj_get_x(s_stick_dot[i]) != nx[i] || lv_obj_get_y(s_stick_dot[i]) != ny[i]) {
                lv_obj_set_pos(s_stick_dot[i], nx[i], ny[i]);
            }
        }
    } else if (s_mode == MODE_MAIN_B) {
        if (lv_arc_get_value(s_lq_arc[0]) != lk.lq_down) {
            lv_arc_set_value(s_lq_arc[0], lk.lq_down);
        }
        if (lv_arc_get_value(s_lq_arc[1]) != lk.lq_up) {
            lv_arc_set_value(s_lq_arc[1], lk.lq_up);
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
        (void)yjc_feedback_play(YJC_FB_BACK);
        break;
    case YJC_KEY_X_ID:
    case YJC_KEY_Y_ID:
    case YJC_KEY_B_ID:
        (void)yjc_feedback_play(YJC_FB_KEY);
        break;
    default:
        break; /* 肩键等特殊场景（开火/撞击）不走按键音/震动 */
    }
    switch (s_mode) {
    case MODE_MAIN_A:
        if (key_id == YJC_KEY_VIEW_ID) {
            show_mode(MODE_MAIN_B);
            ui_hint_show("View 返回 A");
        } else if (key_id == YJC_KEY_MENU_ID) {
            show_mode(MODE_MENU);
            ui_hint_show("左右 切页   A 进入   View 返回");
        }
        break;
    case MODE_MAIN_B:
        if (key_id == YJC_KEY_VIEW_ID) {
            show_mode(MODE_MAIN_A);
            ui_hint_show("Menu 菜单    View 详情");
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
            ui_hint_show("View 返回");
        } else if (key_id == YJC_KEY_VIEW_ID) {
            show_mode(MODE_MAIN_A);
            ui_hint_show("Menu 菜单    View 详情");
        }
        break;
    case MODE_LEVEL2:
        if (s_level2_page == 4 && settings_page_key(key_id)) {
            ui_hint_show(s_set_view == 0 ? "上下 选择  A 进入  View 返回" : "上下 选择  A 确认  View 返回");
            break;
        }
        if (s_level2_page == 0 && model_page_key(key_id)) {
            ui_hint_show(s_model_view == 0 ? "上下 选择   A 进入   View 返回" : "上下 选择   A 确认   View 返回");
            break;
        }
        if (key_id == YJC_KEY_VIEW_ID) {
            show_mode(MODE_MENU);
            ui_hint_show("左右 切页   A 进入   View 返回");
        }
        break;
    default:
        break;
    }
}
