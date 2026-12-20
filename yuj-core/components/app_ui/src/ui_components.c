#include "ui_components.h"

#include <string.h>

#include "ui_theme.h"

static lv_obj_t *s_hint_box;
static lv_obj_t *s_hint_label;
static lv_timer_t *s_hint_timer;
static bool s_hint_persistent;

static void label_style(lv_obj_t *lbl, uint32_t color, const lv_font_t *font)
{
    lv_obj_set_style_text_color(lbl, ui_color(color), 0);
    if (font != NULL) {
        lv_obj_set_style_text_font(lbl, font, 0);
    }
}

static lv_obj_t *plain_obj(lv_obj_t *parent, uint32_t color, uint32_t radius)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_style_bg_color(o, ui_color(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_scrollable(o, false);
    return o;
}

/* 电池闪电折线（相对电池体左上角，坐标随状态缩放） */
static lv_point_precise_t s_bolt_pts[4];
static lv_point_precise_t s_bolt2_pts[6];

void ui_statusbar_create(ui_statusbar_t *sb, lv_obj_t *parent)
{
    memset(sb, 0, sizeof(*sb));
    sb->bar = plain_obj(parent, UI_COLOR_BLACK, 0);
    lv_obj_set_size(sb->bar, 240, UI_STATUS_H);
    lv_obj_set_pos(sb->bar, 0, 0);

    /* 信号格（3 根）：以最长条垂直居中为基准，其余底部对齐，整体底边距状态栏底边 5px */
    static const int hs[3] = {4, 6, 9};
    const int sig_bottom = UI_STATUS_H - 5;
    for (int i = 0; i < 3; i++) {
        lv_obj_t *b = plain_obj(sb->bar, UI_COLOR_TEXT, 1);
        lv_obj_set_size(b, 3, hs[i]);
        lv_obj_set_pos(b, 6 + i * 4, sig_bottom - hs[i]);
    }

    sb->lq = lv_label_create(sb->bar);
    lv_label_set_text(sb->lq, "--");
    label_style(sb->lq, UI_COLOR_TEXT, UI_FONT_BODY);
    lv_obj_set_pos(sb->lq, 22, 3);

    sb->center = lv_label_create(sb->bar);
    lv_label_set_text(sb->center, "");
    label_style(sb->center, UI_COLOR_TEXT, UI_FONT_BODY);
    lv_obj_align(sb->center, LV_ALIGN_TOP_MID, 0, 3);

    /* 电池：描边体 + 正极帽 + 填充 + 数字 + 闪电/故障覆盖 */
    sb->batt = lv_obj_create(sb->bar);
    lv_obj_remove_style_all(sb->batt);
    lv_obj_set_size(sb->batt, UI_BATT_W, UI_BATT_H);
    lv_obj_set_pos(sb->batt, 204, 3);
    lv_obj_set_style_border_width(sb->batt, 1, 0);
    lv_obj_set_style_border_color(sb->batt, ui_color(UI_COLOR_TEXT), 0);
    lv_obj_set_style_radius(sb->batt, 3, 0);
    lv_obj_set_scrollable(sb->batt, false);

    /* 正极凸嘴 2px 宽（左列高 6、右列高 4），挂在状态栏上避免被电池本体裁剪 */
    sb->batt_tip = plain_obj(sb->bar, UI_COLOR_TEXT, 0);
    lv_obj_set_size(sb->batt_tip, 1, 6);
    lv_obj_set_pos(sb->batt_tip, 204 + UI_BATT_W, 7);
    sb->batt_tip2 = plain_obj(sb->bar, UI_COLOR_TEXT, 0);
    lv_obj_set_size(sb->batt_tip2, 1, 4);
    lv_obj_set_pos(sb->batt_tip2, 204 + UI_BATT_W + 1, 8);

    sb->batt_fill = plain_obj(sb->batt, UI_COLOR_TEXT, 2);
    lv_obj_set_size(sb->batt_fill, 12, UI_BATT_H - 4);
    lv_obj_set_pos(sb->batt_fill, 1, 1);

    sb->batt_label = lv_label_create(sb->batt);
    lv_label_set_text(sb->batt_label, "82%");
    label_style(sb->batt_label, UI_COLOR_BG, &lv_font_montserrat_10);
    lv_obj_center(sb->batt_label);

    sb->batt_bolt = lv_line_create(sb->batt);
    lv_obj_set_style_line_color(sb->batt_bolt, ui_color(UI_COLOR_TEXT), 0);
    lv_obj_set_style_line_width(sb->batt_bolt, 2, 0);
    lv_obj_set_hidden(sb->batt_bolt, true);

    sb->batt_fault = lv_label_create(sb->batt);
    lv_label_set_text(sb->batt_fault, "!");
    label_style(sb->batt_fault, UI_COLOR_RED, &lv_font_montserrat_10);
    lv_obj_center(sb->batt_fault);
    lv_obj_set_hidden(sb->batt_fault, true);
}

void ui_statusbar_update(ui_statusbar_t *sb, int lq_down, int lq_up, const char *center_text, uint8_t pct,
                         ui_batt_state_t batt)
{
    /* 仅内容变化才刷新：10Hz 调用下避免无谓 invalidate/重绘（core0 与 input 共用） */
    static char s_lq_last[24];
    static char s_ctr_last[24];
    static uint8_t s_pct_last = 0xFF;
    static ui_batt_state_t s_batt_last = (ui_batt_state_t)0xFF;

    char buf[24];
    lv_snprintf(buf, sizeof(buf), "%d/%d", lq_down, lq_up);
    if (strcmp(buf, s_lq_last) != 0) {
        strcpy(s_lq_last, buf);
        lv_label_set_text(sb->lq, buf);
    }
    if (center_text != NULL && strcmp(center_text, s_ctr_last) != 0) {
        strcpy(s_ctr_last, center_text);
        lv_label_set_text(sb->center, center_text);
    }
    if (pct == s_pct_last && batt == s_batt_last) {
        return;
    }
    s_pct_last = pct;
    s_batt_last = batt;

    bool low = (batt == UI_BATT_LOW || batt == UI_BATT_FAULT);
    uint32_t stroke = low ? UI_COLOR_RED : UI_COLOR_TEXT;
    lv_obj_set_style_border_color(sb->batt, ui_color(stroke), 0);
    lv_obj_set_style_bg_color(sb->batt_tip, ui_color(stroke), 0);
    lv_obj_set_style_bg_color(sb->batt_tip2, ui_color(stroke), 0);
    lv_obj_set_style_bg_color(sb->batt_fill, ui_color(low ? UI_COLOR_RED : UI_COLOR_TEXT), 0);
    int fw = (int)((UI_BATT_W - 4) * pct / 100);
    if (fw < 2) {
        fw = 2;
    }
    lv_obj_set_width(sb->batt_fill, fw);

    bool charging = (batt == UI_BATT_SLOW || batt == UI_BATT_FAST);
    if (charging || batt == UI_BATT_FAULT) {
        lv_obj_set_hidden(sb->batt_label, true);
    } else {
        lv_obj_set_hidden(sb->batt_label, false);
        lv_snprintf(buf, sizeof(buf), "%u%%", pct);
        lv_label_set_text(sb->batt_label, buf);
        lv_obj_set_style_text_color(sb->batt_label, ui_color(pct >= 50 ? UI_COLOR_BG : UI_COLOR_TEXT), 0);
    }

    if (!charging) {
        lv_obj_set_hidden(sb->batt_bolt, true);
    } else {
        lv_obj_set_hidden(sb->batt_bolt, false);
        int cx = UI_BATT_W / 2;
        int cy = UI_BATT_H / 2;
        if (batt == UI_BATT_SLOW) {
            s_bolt_pts[0] = (lv_point_precise_t){cx + 2, cy - 5};
            s_bolt_pts[1] = (lv_point_precise_t){cx - 3, cy + 1};
            s_bolt_pts[2] = (lv_point_precise_t){cx + 0, cy + 1};
            s_bolt_pts[3] = (lv_point_precise_t){cx - 2, cy + 5};
            lv_line_set_points(sb->batt_bolt, s_bolt_pts, 4);
        } else {
            s_bolt2_pts[0] = (lv_point_precise_t){cx + 3, cy - 5};
            s_bolt2_pts[1] = (lv_point_precise_t){cx - 2, cy - 1};
            s_bolt2_pts[2] = (lv_point_precise_t){cx + 1, cy - 1};
            s_bolt2_pts[3] = (lv_point_precise_t){cx - 1, cy + 2};
            s_bolt2_pts[4] = (lv_point_precise_t){cx + 2, cy + 2};
            s_bolt2_pts[5] = (lv_point_precise_t){cx - 3, cy + 5};
            lv_line_set_points(sb->batt_bolt, s_bolt2_pts, 6);
        }
    }

    if (batt == UI_BATT_FAULT) {
        lv_obj_set_hidden(sb->batt_fault, false);
    } else {
        lv_obj_set_hidden(sb->batt_fault, true);
    }
}

void ui_indicators_create(ui_indicators_t *ind, lv_obj_t *parent, uint8_t count)
{
    if (count > 8) {
        count = 8;
    }
    memset(ind, 0, sizeof(*ind));
    ind->count = count;
    /* 线框 §16：圆角矩形 h10，未选 15、选中 20，间距 13 */
    const int w_sel = 20, w_unsel = 15, h = 10, gap = 13;
    int total = (count > 0) ? w_sel + (count - 1) * (w_unsel + gap) : 0;
    ind->box = lv_obj_create(parent);
    lv_obj_remove_style_all(ind->box);
    lv_obj_set_size(ind->box, total, h);
    lv_obj_set_style_bg_opa(ind->box, LV_OPA_TRANSP, 0);
    for (uint8_t i = 0; i < count; i++) {
        ind->pills[i] = plain_obj(ind->box, UI_COLOR_PURPLE, 50);
        lv_obj_set_size(ind->pills[i], w_unsel, h);
        lv_obj_set_pos(ind->pills[i], i * (w_unsel + gap), 0);
    }
}

void ui_indicators_update(ui_indicators_t *ind, uint8_t selected)
{
    const int w_sel = 20, w_unsel = 15, gap = 13;
    int x = 0;
    for (uint8_t i = 0; i < ind->count; i++) {
        bool sel = (i == selected);
        int w = sel ? w_sel : w_unsel;
        lv_obj_set_width(ind->pills[i], w);
        lv_obj_set_style_bg_color(ind->pills[i], ui_color(sel ? UI_COLOR_ACCENT : UI_COLOR_PURPLE), 0);
        lv_obj_set_pos(ind->pills[i], x, 0);
        x += w + gap;
    }
}

static void hint_timer_cb(lv_timer_t *t)
{
    (void)t;
    if (!s_hint_persistent && s_hint_box != NULL) {
        lv_obj_set_hidden(s_hint_box, true);
    }
    lv_timer_pause(s_hint_timer);
}

void ui_hint_create(lv_obj_t *parent)
{
    s_hint_box = lv_obj_create(parent);
    lv_obj_remove_style_all(s_hint_box);
    lv_obj_set_size(s_hint_box, 240, UI_HINT_H);
    lv_obj_align(s_hint_box, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(s_hint_box, ui_color(UI_COLOR_BLACK), 0);
    lv_obj_set_style_bg_opa(s_hint_box, 140, 0);
    lv_obj_set_scrollable(s_hint_box, false);

    s_hint_label = lv_label_create(s_hint_box);
    lv_label_set_text(s_hint_label, "");
    label_style(s_hint_label, UI_COLOR_TEXT, UI_FONT_BODY);
    lv_obj_center(s_hint_label);

    s_hint_timer = lv_timer_create(hint_timer_cb, 5000, NULL);
    lv_timer_pause(s_hint_timer);
}

void ui_hint_show(const char *text)
{
    if (s_hint_box == NULL) {
        return;
    }
    lv_label_set_text(s_hint_label, text == NULL ? "" : text);
    lv_obj_set_hidden(s_hint_box, false);
    if (!s_hint_persistent) {
        lv_timer_reset(s_hint_timer);
        lv_timer_resume(s_hint_timer);
    }
}

void ui_hint_set_persistent(bool persistent)
{
    s_hint_persistent = persistent;
}
