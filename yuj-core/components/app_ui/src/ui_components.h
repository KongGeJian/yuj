#pragma once

#include "lvgl.h"

typedef enum {
    UI_BATT_NORMAL = 0,
    UI_BATT_LOW,
    UI_BATT_FULL,
    UI_BATT_SLOW,
    UI_BATT_FAST,
    UI_BATT_FAULT
} ui_batt_state_t;

typedef struct {
    lv_obj_t *bar;
    lv_obj_t *lq;
    lv_obj_t *center;
    lv_obj_t *batt;
    lv_obj_t *batt_tip;
    lv_obj_t *batt_tip2;
    lv_obj_t *batt_fill;
    lv_obj_t *batt_label;
    lv_obj_t *batt_sym;
} ui_statusbar_t;

typedef struct {
    lv_obj_t *box;
    lv_obj_t *pills[8];
    uint8_t count;
} ui_indicators_t;

/* 状态栏：左信号格+LQ，中文本，右电池（百分比/符号在电池左侧） */
void ui_statusbar_create(ui_statusbar_t *sb, lv_obj_t *parent);
void ui_statusbar_update(ui_statusbar_t *sb, int lq_down, int lq_up, const char *center_text, uint8_t pct,
                         ui_batt_state_t batt);

/* 一级指示器（圆角胶囊） */
void ui_indicators_create(ui_indicators_t *ind, lv_obj_t *parent, uint8_t count);
void ui_indicators_update(ui_indicators_t *ind, uint8_t selected);

/* 底部提示浮层（5s 自动隐藏；persistent 常驻） */
void ui_hint_create(lv_obj_t *parent);
void ui_hint_show(const char *text);
void ui_hint_set_persistent(bool persistent);

/* 通用页面控件封装（页面内部共用） */
lv_obj_t *ui_plain(lv_obj_t *parent, uint32_t color, uint32_t radius);
lv_obj_t *ui_text(lv_obj_t *parent, const char *s, uint32_t color);
void ui_text_update(lv_obj_t *l, const char *s);
void ui_navbar(lv_obj_t *parent, const char *path);
void ui_row_set_selected(lv_obj_t *row, bool sel);
void ui_row_set_value(lv_obj_t *row, const char *value);
void ui_row_set_value_color(lv_obj_t *row, uint32_t color);
lv_obj_t *ui_page_row_sized(lv_obj_t *parent, int y, const char *label, const char *value, bool sel, int h);
lv_obj_t *ui_page_row_at(lv_obj_t *parent, int y, const char *label, const char *value, bool sel);
lv_obj_t *ui_page_row(lv_obj_t *parent, uint8_t idx, const char *label, const char *value, bool sel, int top);
