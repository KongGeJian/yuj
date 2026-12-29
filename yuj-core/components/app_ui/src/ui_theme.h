#pragma once

#include "lvgl.h"

LV_FONT_DECLARE(yj_font_14);
LV_FONT_DECLARE(yj_font_16);
LV_FONT_DECLARE(yj_font_20);

#define UI_FONT_BODY  (&yj_font_14)
#define UI_FONT_NAV   (&yj_font_16)
#define UI_FONT_TITLE (&yj_font_20)

/* 主题常量（暗色主题；规范见 yuj-core/docs/system-design.md §3.1） */
#define UI_COLOR_BG     0x080D18
#define UI_COLOR_CARD   0x1E293B
#define UI_COLOR_BORDER 0x334155
#define UI_COLOR_TEXT   0xF8FAFC
#define UI_COLOR_TEXT2  0x94A3B8
#define UI_COLOR_ACCENT 0x3B82F6
#define UI_COLOR_PURPLE 0x8B5CF6
#define UI_COLOR_GREEN  0x22C55E
#define UI_COLOR_RED    0xEF4444
#define UI_COLOR_SEL    0x1E3A8A
#define UI_COLOR_RING   0x4B5563
#define UI_COLOR_BLACK  0x000000

#define UI_RADIUS_FRAME 12
#define UI_RADIUS_CARD  10
#define UI_RADIUS_ROW   8
#define UI_STATUS_H     20
#define UI_NAVBAR_H     24
#define UI_HINT_H       20
#define UI_BATT_W       26
#define UI_BATT_H       13

static inline lv_color_t ui_color(uint32_t hex)
{
    return lv_color_hex(hex);
}
