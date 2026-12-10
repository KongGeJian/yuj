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

typedef enum { MODE_MAIN_A = 0, MODE_MAIN_B, MODE_MENU, MODE_LEVEL2 } ui_mode_t;

#define MENU_PAGES 5
static const char *k_menu_titles[MENU_PAGES] = {"模型管理", "游戏大厅", "模拟手柄", "网络信息", "系统设置"};

static ui_mode_t s_mode = MODE_MAIN_A;
static uint8_t s_menu_page;
static uint8_t s_level2_page;
static uint8_t s_model_view; /* 0 主 / 1 列表 / 2 模板 / 3 设置 */
static uint8_t s_model_sel;
static lv_obj_t *s_l2_rows[8];
static uint8_t s_l2_row_count;
static lv_obj_t *s_l2_hdr;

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
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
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

    /* 模型与链路摘要 */
    s_model_lbl = text(s_main_a, "轮式车 车01", UI_COLOR_TEXT);
    lv_obj_set_pos(s_model_lbl, 75, 60);
    s_link_lbl = text(s_main_a, "在线 --", UI_COLOR_GREEN);
    lv_obj_set_pos(s_link_lbl, 75, 80);

    /* 摇杆 */
    for (int i = 0; i < 2; i++) {
        lv_obj_t *ring = plain(s_main_a, UI_COLOR_BG, 64);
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
        lv_obj_t *tile = plain(s_menu, UI_COLOR_ACCENT, 22);
        lv_obj_set_size(tile, 96, 96);
        lv_obj_set_pos(tile, 72, 34);
        if (i == 1) {
            lv_obj_set_style_bg_color(tile, ui_color(UI_COLOR_PURPLE), 0);
        } else if (i == 2) {
            lv_obj_set_style_bg_color(tile, ui_color(0x06B6D4), 0);
        } else if (i == 3) {
            lv_obj_set_style_bg_color(tile, ui_color(0x3B82F6), 0);
        } else if (i == 4) {
            lv_obj_set_style_bg_color(tile, ui_color(0x64748B), 0);
        }
        lv_obj_add_flag(tile, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_user_data(tile, (void *)(intptr_t)(i + 1));
        lv_obj_t *lbl = lv_label_create(s_menu);
        lv_label_set_text(lbl, k_menu_titles[i]);
        lv_obj_set_style_text_font(lbl, UI_FONT_TITLE, 0);
        lv_obj_set_style_text_color(lbl, ui_color(UI_COLOR_TEXT), 0);
        lv_obj_set_pos(lbl, 120 - (int)strlen(k_menu_titles[i]) * 3, 140);
        lv_obj_add_flag(lbl, LV_OBJ_FLAG_HIDDEN);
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
                lv_obj_clear_flag(c, LV_OBJ_FLAG_HIDDEN);
            } else {
                lv_obj_add_flag(c, LV_OBJ_FLAG_HIDDEN);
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
        lv_snprintf(labels[n++], 32, "模板: %s", yjc_model_template_name(m->tpl));
        lv_snprintf(labels[n++], 32, "通道 1: 源%u 反向%d", m->source[0], m->invert[0]);
        lv_snprintf(labels[n++], 32, "通道 2: 源%u 反向%d", m->source[1], m->invert[1]);
        lv_snprintf(labels[n++], 32, "EXPO ch1 %u", m->expo[1]);
    }
    s_l2_row_count = n;
    if (s_model_sel >= n) {
        s_model_sel = 0;
    }
    for (uint8_t i = 0; i < n; i++) {
        lv_obj_t *row = plain(s_level2, i == s_model_sel ? UI_COLOR_SEL : UI_COLOR_CARD, UI_RADIUS_ROW);
        lv_obj_set_size(row, 216, 36);
        lv_obj_set_pos(row, 12, 34 + i * 42);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_border_color(row, ui_color(UI_COLOR_BORDER), 0);
        lv_obj_t *rl = text(row, labels[i], UI_COLOR_TEXT);
        lv_obj_align(rl, LV_ALIGN_LEFT_MID, 8, 0);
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
    if (key_id == YJC_KEY_A_ID) {
        if (s_model_view == 0) {
            if (s_model_sel == 1) {
                s_model_view = 1;
            } else if (s_model_sel == 2) {
                s_model_view = 2;
            } else if (s_model_sel == 3) {
                s_model_view = 3;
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

static void show_mode(ui_mode_t m)
{
    s_mode = m;
    lv_obj_add_flag(s_main_a, m == MODE_MAIN_A ? 0 : LV_OBJ_FLAG_HIDDEN);
    if (m != MODE_MAIN_A) {
        lv_obj_add_flag(s_main_a, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_clear_flag(s_main_a, LV_OBJ_FLAG_HIDDEN);
    }
    if (m == MODE_MAIN_B) {
        lv_obj_clear_flag(s_main_b, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_main_b, LV_OBJ_FLAG_HIDDEN);
    }
    if (m == MODE_MENU) {
        lv_obj_clear_flag(s_menu, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_menu, LV_OBJ_FLAG_HIDDEN);
    }
    if (m != MODE_LEVEL2 && s_level2 != NULL) {
        lv_obj_add_flag(s_level2, LV_OBJ_FLAG_HIDDEN);
    } else if (m == MODE_LEVEL2 && s_level2 != NULL) {
        lv_obj_clear_flag(s_level2, LV_OBJ_FLAG_HIDDEN);
    }
}

void ui_pages_init(void)
{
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

void ui_pages_tick(void)
{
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

    int lq_dn = 0, lq_up = 0;
    uint8_t pct = pw_ok ? pw.level : 0;
    ui_batt_state_t bs = pw_ok ? batt_state(&pw) : UI_BATT_NORMAL;
    ui_statusbar_update(&s_sb, lq_dn, lq_up, center, pct, bs);

    if (!in_ok) {
        return;
    }

    if (s_mode == MODE_MAIN_A) {
        lv_label_set_text(s_model_lbl, yjc_model_current()->name);
        for (int i = 0; i < 4; i++) {
            int pos = in.switches[i] + 1; /* -1..1 → 0..2 */
            for (int p = 0; p < 3; p++) {
                lv_obj_set_style_bg_color(s_lev_cell[i][p],
                                          ui_color(p == pos ? UI_COLOR_ACCENT : UI_COLOR_BORDER), 0);
            }
        }
        for (int i = 0; i < 2; i++) {
            int v = (in.axes[YJC_AXIS_KNOB_L + i] + 1000) / 20;
            lv_arc_set_value(s_knob_arc[i], v);
            char b[8];
            lv_snprintf(b, sizeof(b), "%d", v);
            lv_label_set_text(s_knob_lbl[i], b);
        }
        int x0 = in.axes[0] * 24 / 1000;
        int y0 = in.axes[1] * 24 / 1000;
        int x1 = in.axes[2] * 24 / 1000;
        int y1 = in.axes[3] * 24 / 1000;
        lv_obj_set_pos(s_stick_dot[0], 32 + 28 + x0, 190 + 28 + y0);
        lv_obj_set_pos(s_stick_dot[1], 144 + 28 + x1, 190 + 28 + y1);
    } else if (s_mode == MODE_MAIN_B) {
        lv_arc_set_value(s_lq_arc[0], 98);
        lv_arc_set_value(s_lq_arc[1], 97);
        char b[32];
        lv_snprintf(b, sizeof(b), "TX %u.%02uV  RX --", pw.mv / 100, pw.mv % 100);
        lv_label_set_text(s_v_lbl, b);
        uint16_t ch[YJC_MODEL_CHANNELS];
        if (yjc_model_apply_channels(ch)) {
            for (int i = 0; i < 12; i++) {
                lv_bar_set_value(s_ch_bar[i], ch[i], LV_ANIM_OFF);
            }
        }
    }
}

void ui_pages_key(uint8_t key_id, int event_id)
{
    if (event_id != YJC_KEY_DOWN) {
        return;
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
