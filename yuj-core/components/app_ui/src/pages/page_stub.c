#include "ui_internal.h"

/* 阶段二/三占位页：游戏大厅 / 模拟手柄 / 网络信息（实现时各自替换为 page_<域>.c） */
void page_stub_build(lv_obj_t *parent, uint8_t page)
{
    if (s_level2 != NULL) {
        lv_obj_del(s_level2);
    }
    s_level2 = lv_obj_create(parent);
    lv_obj_remove_style_all(s_level2);
    lv_obj_set_size(s_level2, 240, 300);
    lv_obj_set_style_bg_color(s_level2, ui_color(UI_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(s_level2, LV_OPA_COVER, 0);

    /* 模拟手柄（页 2）为目录页显示 NavBar；游戏大厅/网络信息为叶子页顶格 */
    const bool has_nav = (page == 2u);
    if (has_nav) {
        ui_navbar(s_level2, "/");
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
        lv_obj_t *row = ui_plain(s_level2, UI_COLOR_CARD, UI_RADIUS_ROW);
        lv_obj_set_size(row, 216, 36);
        lv_obj_set_pos(row, 12, (has_nav ? 34 : 8) + i * 42);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_border_color(row, ui_color(UI_COLOR_BORDER), 0);
        lv_obj_t *rl = ui_text(row, label, UI_COLOR_TEXT);
        lv_obj_align(rl, LV_ALIGN_LEFT_MID, 8, 0);
        lv_obj_t *arrow = ui_text(row, ">", UI_VALUE_ACTION);
        lv_obj_align(arrow, LV_ALIGN_RIGHT_MID, -8, 0);
    }
}

static const char *stub_hint(void)
{
    return "↑↓ 选择  A 进入  B 返回";
}

const ui_page_ops_t stub_page_ops = {
    .enter = NULL,
    .on_key = NULL,
    .on_tick = NULL,
    .hint = stub_hint,
    .leave = NULL,
    .modal_key = NULL,
};
