#include "ui_components.h"

#include <string.h>

#include "ui_theme.h"
#include "assets/icons_gen.h"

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

/* 电池体位置/尺寸（状态栏右上角） */
#define UI_BATT_X       204
#define UI_BATT_Y       3
#define UI_BATT_SYM_W   10
#define UI_BATT_SYM_GAP 2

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

    /* 电池：描边体 + 正极帽 + 填充；百分比/充放电符号在电池左侧外部同槽互斥 */
    sb->batt = lv_obj_create(sb->bar);
    lv_obj_remove_style_all(sb->batt);
    lv_obj_set_size(sb->batt, UI_BATT_W, UI_BATT_H);
    lv_obj_set_pos(sb->batt, UI_BATT_X, UI_BATT_Y);
    lv_obj_set_style_border_width(sb->batt, 1, 0);
    lv_obj_set_style_border_color(sb->batt, ui_color(UI_COLOR_TEXT), 0);
    lv_obj_set_style_radius(sb->batt, 3, 0);
    lv_obj_set_scrollable(sb->batt, false);

    /* 正极凸嘴 2px 宽（左列高 6、右列高 4），挂在状态栏上避免被电池本体裁剪 */
    sb->batt_tip = plain_obj(sb->bar, UI_COLOR_TEXT, 0);
    lv_obj_set_size(sb->batt_tip, 1, 6);
    lv_obj_set_pos(sb->batt_tip, UI_BATT_X + UI_BATT_W, UI_BATT_Y + 4);
    sb->batt_tip2 = plain_obj(sb->bar, UI_COLOR_TEXT, 0);
    lv_obj_set_size(sb->batt_tip2, 1, 4);
    lv_obj_set_pos(sb->batt_tip2, UI_BATT_X + UI_BATT_W + 1, UI_BATT_Y + 5);

    sb->batt_fill = plain_obj(sb->batt, UI_COLOR_TEXT, 2);
    lv_obj_set_size(sb->batt_fill, 12, UI_BATT_H - 4);
    lv_obj_set_pos(sb->batt_fill, 1, 1);

    sb->batt_label = lv_label_create(sb->bar);
    lv_label_set_text(sb->batt_label, "82%");
    label_style(sb->batt_label, UI_COLOR_TEXT, &lv_font_montserrat_10);
    lv_label_set_long_mode(sb->batt_label, LV_LABEL_LONG_CLIP);
    lv_obj_set_width(sb->batt_label, UI_BATT_W);
    lv_obj_set_style_text_align(sb->batt_label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(sb->batt_label, UI_BATT_X - UI_BATT_W, UI_BATT_Y + 1);

    sb->batt_sym = lv_image_create(sb->bar);
    lv_image_set_src(sb->batt_sym, &ic_batt_slow);
    lv_obj_set_pos(sb->batt_sym, UI_BATT_X - UI_BATT_SYM_GAP - UI_BATT_SYM_W,
                   UI_BATT_Y + (UI_BATT_H - UI_BATT_SYM_W) / 2);
    lv_obj_set_hidden(sb->batt_sym, true);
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

    const lv_image_dsc_t *sym = NULL;
    if (batt == UI_BATT_SLOW) {
        sym = &ic_batt_slow;
    } else if (batt == UI_BATT_FAST) {
        sym = &ic_batt_fast;
    } else if (batt == UI_BATT_FAULT) {
        sym = &ic_batt_fault;
    }
    if (sym != NULL) {
        lv_obj_set_hidden(sb->batt_label, true);
        lv_image_set_src(sb->batt_sym, sym);
        lv_obj_set_hidden(sb->batt_sym, false);
    } else {
        lv_obj_set_hidden(sb->batt_sym, true);
        lv_obj_set_hidden(sb->batt_label, false);
        lv_snprintf(buf, sizeof(buf), "%u%%", pct);
        lv_label_set_text(sb->batt_label, buf);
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

/* ---- 通用页面控件（供各页面共用） ---- */
lv_obj_t *ui_plain(lv_obj_t *parent, uint32_t color, uint32_t radius)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_style_bg_color(o, ui_color(color), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_scrollable(o, false);
    return o;
}

lv_obj_t *ui_text(lv_obj_t *parent, const char *s, uint32_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, s);
    lv_obj_set_style_text_color(l, ui_color(color), 0);
    lv_obj_set_style_text_font(l, UI_FONT_BODY, 0);
    return l;
}

void ui_text_update(lv_obj_t *l, const char *s)
{
    const char *cur = lv_label_get_text(l);
    if (cur == NULL || strcmp(cur, s) != 0) {
        lv_label_set_text(l, s);
    }
}

void ui_navbar(lv_obj_t *parent, const char *path)
{
    lv_obj_t *bar = ui_plain(parent, UI_COLOR_BG, 0);
    lv_obj_set_size(bar, 240, UI_NAVBAR_H);
    lv_obj_set_pos(bar, 0, 0);
    lv_obj_t *l = ui_text(bar, path, UI_COLOR_TEXT);
    lv_obj_set_style_text_font(l, UI_FONT_NAV, 0);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 4, 0);
    /* 完整层级路径较长时降一档字号并收紧字距，保证不截断 */
    lv_obj_update_layout(l);
    if (lv_obj_get_width(l) > 232) {
        lv_obj_set_style_text_font(l, UI_FONT_BODY, 0);
        lv_obj_set_style_text_letter_space(l, -1, 0);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 4, 0);
    }
    lv_obj_t *div = ui_plain(bar, UI_COLOR_CARD, 0);
    lv_obj_set_size(div, 240, 1);
    lv_obj_set_pos(div, 0, UI_NAVBAR_H - 1);
}

void ui_row_set_selected(lv_obj_t *row, bool sel)
{
    if (row != NULL) {
        lv_obj_set_style_bg_color(row, ui_color(sel ? UI_COLOR_SEL : UI_COLOR_CARD), 0);
    }
}

void ui_row_set_value(lv_obj_t *row, const char *value)
{
    if (row != NULL && lv_obj_get_child_count(row) > 1u) {
        lv_label_set_text(lv_obj_get_child(row, 1), value);
    }
}

void ui_row_set_value_color(lv_obj_t *row, uint32_t color)
{
    if (row != NULL && lv_obj_get_child_count(row) > 1u) {
        lv_obj_set_style_text_color(lv_obj_get_child(row, 1), ui_color(color), 0);
    }
}

lv_obj_t *ui_page_row_sized(lv_obj_t *parent, int y, const char *label, const char *value, bool sel, int h)
{
    lv_obj_t *row = ui_plain(parent, sel ? UI_COLOR_SEL : UI_COLOR_CARD, UI_RADIUS_ROW);
    lv_obj_set_size(row, 216, h);
    lv_obj_set_pos(row, 12, y);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_border_color(row, ui_color(UI_COLOR_BORDER), 0);
    lv_obj_t *rl = ui_text(row, label, UI_COLOR_TEXT);
    lv_obj_align(rl, LV_ALIGN_LEFT_MID, 8, 0);
    if (value != NULL && value[0] != '\0') {
        lv_obj_t *vl = ui_text(row, value, UI_COLOR_TEXT2);
        lv_obj_align(vl, LV_ALIGN_RIGHT_MID, -8, 0);
    }
    return row;
}

lv_obj_t *ui_page_row_at(lv_obj_t *parent, int y, const char *label, const char *value, bool sel)
{
    return ui_page_row_sized(parent, y, label, value, sel, 30);
}

lv_obj_t *ui_page_row(lv_obj_t *parent, uint8_t idx, const char *label, const char *value, bool sel, int top)
{
    return ui_page_row_at(parent, top + idx * 34, label, value, sel);
}
