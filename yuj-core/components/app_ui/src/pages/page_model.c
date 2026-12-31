#include "ui_internal.h"
static uint8_t s_model_view; /* 0 主 / 1 列表 / 2 模板 / 3 设置 / 4 重命名 */
static uint8_t s_model_sel;
static uint8_t s_model_back_sel; /* 返回模型管理主视图时恢复的焦点行 */
#define MODEL_RENAME_ROWS 5u
#define MODEL_RENAME_COLS 8u
static char s_model_rename_buf[YJC_MODEL_NAME_MAX];
static uint8_t s_model_rename_row;
static uint8_t s_model_rename_col;
static lv_obj_t *s_rename_cells[MODEL_RENAME_ROWS][MODEL_RENAME_COLS];
static lv_obj_t *s_rename_name_lbl;
static uint8_t s_ms_tab; /* 模型设置页签：0 通道 / 1 失控 / 2 输出 / 3 绑定 */
static uint8_t s_ms_ch;  /* 模型设置当前通道 0..11 */
static bool s_ms_edit;   /* 模型设置编辑态 */
static lv_obj_t *s_l2_rows[8];
static uint8_t s_l2_row_count;
static void model_page_build(void);
static void model_rows_set_sel(uint8_t old_sel, uint8_t new_sel);
static uint32_t s_refresh_s;
static const char *source_name(uint8_t src)
{
    static const char *k_src[12] = {"摇杆 L-X", "摇杆 L-Y", "摇杆 R-X", "摇杆 R-Y", "旋钮 L",   "旋钮 R",
                                    "拨杆1",    "拨杆2",    "拨杆3",    "拨杆4",    "固定中位", "固定中位"};
    return src < 12u ? k_src[src] : k_src[10];
}

static uint8_t model_settings_row_count(void)
{
    if (s_ms_tab == 0u) {
        return 7u;
    }
    if (s_ms_tab == 3u) {
        return 4u;
    }
    return 2u;
}

static void model_settings_tabs_build(lv_obj_t *parent)
{
    static const char *const tabs[4] = {"通道", "失控", "输出", "绑定"};
    for (uint8_t i = 0; i < 4u; i++) {
        lv_obj_t *t = ui_text(parent, tabs[i], i == s_ms_tab ? UI_COLOR_ACCENT : UI_COLOR_TEXT2);
        lv_obj_set_width(t, 54);
        lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(t, 6 + i * 58, 27);
    }
    lv_obj_t *ul = ui_plain(parent, UI_COLOR_ACCENT, 1);
    lv_obj_set_size(ul, 28, 2);
    lv_obj_set_pos(ul, 19 + s_ms_tab * 58, 44);
}

static uint8_t model_fill_channel_rows(const yjc_model_t *m, uint8_t ch, char labels[8][40], char values[8][24],
                                       uint32_t colors[8])
{
    const uint8_t n = 7u;
    lv_snprintf(labels[0], 40, "通道");
    lv_snprintf(values[0], 24, "CH%u/12", (unsigned)(ch + 1u));
    lv_snprintf(labels[1], 40, "源");
    lv_snprintf(values[1], 24, "%s", source_name(m->source[ch]));
    lv_snprintf(labels[2], 40, "反向");
    lv_snprintf(values[2], 24, "%s", m->invert[ch] ? "开" : "关");
    lv_snprintf(labels[3], 40, "行程下限");
    lv_snprintf(values[3], 24, "%uus", (unsigned)m->min_us[ch]);
    lv_snprintf(labels[4], 40, "行程上限");
    lv_snprintf(values[4], 24, "%uus", (unsigned)m->max_us[ch]);
    lv_snprintf(labels[5], 40, "微调");
    lv_snprintf(values[5], 24, "%+d", (int)m->trim[ch]);
    lv_snprintf(labels[6], 40, "EXPO");
    lv_snprintf(values[6], 24, "%u.%02u", (unsigned)(m->expo[ch] / 1000u), (unsigned)((m->expo[ch] % 1000u) / 10u));
    for (uint8_t i = 0; i < n; i++) {
        colors[i] = UI_VALUE_EDIT;
    }
    return n;
}

static uint8_t model_fill_failsafe_rows(const yjc_model_t *m, uint8_t ch, char labels[8][40], char values[8][24],
                                        uint32_t colors[8])
{
    lv_snprintf(labels[0], 40, "通道");
    lv_snprintf(values[0], 24, "CH%u/12", (unsigned)(ch + 1u));
    lv_snprintf(labels[1], 40, "失控值");
    lv_snprintf(values[1], 24, "%uus", (unsigned)m->failsafe_us[ch]);
    colors[0] = UI_VALUE_EDIT;
    colors[1] = UI_VALUE_EDIT;
    return 2u;
}

static uint8_t model_fill_output_rows(char labels[8][40], char values[8][24])
{
    lv_snprintf(labels[0], 40, "输出通道");
    lv_snprintf(values[0], 24, "12");
    lv_snprintf(labels[1], 40, "输出模式");
    lv_snprintf(values[1], 24, "待实现");
    return 2u;
}

static const char *model_binding_status_text(const yjc_link_status_t *lk, bool bound, uint32_t *color)
{
    static char btxt[24];
    const bool running = (lk->bind == YJ_LINK_BIND_RUNNING);
    if (running) {
        uint8_t rd = lk->bind_round ? lk->bind_round : 1u;
        if (rd > YJC_LINK_BIND_ROUNDS) {
            rd = YJC_LINK_BIND_ROUNDS;
        }
        lv_snprintf(btxt, sizeof(btxt), "绑定中 %u/%u", (unsigned)rd, (unsigned)YJC_LINK_BIND_ROUNDS);
        *color = UI_VALUE_ACTION;
    } else if (lk->bind == YJ_LINK_BIND_TIMEOUT || lk->bind == YJ_LINK_BIND_ERROR) {
        lv_snprintf(btxt, sizeof(btxt), "绑定失败");
        *color = UI_VALUE_ERROR;
    } else if (bound) {
        lv_snprintf(btxt, sizeof(btxt), "已绑定");
        *color = UI_VALUE_GUIDE;
    } else {
        lv_snprintf(btxt, sizeof(btxt), "未绑定");
        *color = UI_VALUE_INFO;
    }
    return btxt;
}

static uint8_t model_fill_binding_rows(char labels[8][40], char values[8][24], uint32_t colors[8])
{
    yjc_model_binding_t b;
    yjc_link_status_t lk;
    bool bound = yjc_model_binding_get(yjc_model_current_index(), &b);
    (void)yjc_link_status(&lk);
    const bool running = (lk.bind == YJ_LINK_BIND_RUNNING);

    lv_snprintf(labels[0], 40, "绑定状态");
    lv_snprintf(values[0], 24, "%s", model_binding_status_text(&lk, bound, &colors[0]));
    lv_snprintf(labels[1], 40, "设备地址");
    if (bound) {
        lv_snprintf(values[1], 24, "%02X %02X %02X %02X %02X", (unsigned)b.addr[0], (unsigned)b.addr[1],
                    (unsigned)b.addr[2], (unsigned)b.addr[3], (unsigned)b.addr[4]);
    } else {
        lv_snprintf(values[1], 24, "--");
    }
    lv_snprintf(labels[2], 40, "跳频种子");
    if (bound) {
        lv_snprintf(values[2], 24, "%08X", (unsigned)b.seed);
    } else {
        lv_snprintf(values[2], 24, "--");
    }
    lv_snprintf(labels[3], 40, "绑定操作");
    colors[3] = running ? UI_VALUE_INFO : UI_VALUE_ACTION;
    lv_snprintf(values[3], 24, "%s", running ? "绑定中..." : (bound ? "解除绑定" : "发起绑定"));
    return 4u;
}

static void model_settings_rows_build(lv_obj_t *parent, const char labels[8][40], const char values[8][24],
                                      const uint32_t colors[8], uint8_t n)
{
    s_l2_row_count = n;
    if (s_model_sel >= n) {
        s_model_sel = 0;
    }
    memset(s_l2_rows, 0, sizeof(s_l2_rows));
    for (uint8_t i = 0; i < n; i++) {
        const bool sel = (i == s_model_sel);
        lv_obj_t *row = ui_plain(parent, sel ? UI_COLOR_SEL : UI_COLOR_CARD, 6);
        lv_obj_set_size(row, 224, 28);
        lv_obj_set_pos(row, 8, 52 + i * 32);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_border_color(row, ui_color(UI_COLOR_BORDER), 0);
        lv_obj_t *rl = ui_text(row, labels[i], UI_COLOR_TEXT);
        lv_obj_align(rl, LV_ALIGN_LEFT_MID, 8, 0);
        lv_obj_t *vl = ui_text(row, values[i], colors[i]);
        lv_obj_align(vl, LV_ALIGN_RIGHT_MID, -8, 0);
        s_l2_rows[i] = row;
    }
}

static void model_settings_build(lv_obj_t *parent)
{
    model_settings_tabs_build(parent);

    char labels[8][40] = {{0}};
    char values[8][24] = {{0}};
    uint32_t value_colors[8];
    for (uint8_t i = 0; i < 8u; i++) {
        value_colors[i] = UI_VALUE_INFO;
    }
    const yjc_model_t *m = yjc_model_current();
    const uint8_t ch = s_ms_ch;
    uint8_t n = 0;
    if (s_ms_tab == 0u) {
        n = model_fill_channel_rows(m, ch, labels, values, value_colors);
    } else if (s_ms_tab == 1u) {
        n = model_fill_failsafe_rows(m, ch, labels, values, value_colors);
    } else if (s_ms_tab == 2u) {
        n = model_fill_output_rows(labels, values);
    } else {
        n = model_fill_binding_rows(labels, values, value_colors);
    }
    model_settings_rows_build(parent, labels, values, value_colors, n);
}

static const char *const k_rename_keys[MODEL_RENAME_ROWS] = {
    "ABCDEFGH", "IJKLMNOP", "QRSTUVWX", "YZ012345", "6789 _-.",
};

static void model_rename_refresh_name(void)
{
    if (s_rename_name_lbl != NULL) {
        lv_label_set_text(s_rename_name_lbl, s_model_rename_buf[0] != '\0' ? s_model_rename_buf : "_");
    }
}

static void model_rename_build(lv_obj_t *parent)
{
    memset(s_rename_cells, 0, sizeof(s_rename_cells));
    lv_obj_t *nl = ui_text(parent, s_model_rename_buf[0] != '\0' ? s_model_rename_buf : "_", UI_VALUE_EDIT);
    lv_obj_set_pos(nl, 12, 30);
    s_rename_name_lbl = nl;
    lv_obj_t *l1 = ui_text(parent, "↑↓←→ 选字  A 输入", UI_VALUE_GUIDE);
    lv_obj_set_pos(l1, 12, 52);
    lv_obj_t *l2 = ui_text(parent, "X 删除  Y 保存  B 返回", UI_VALUE_GUIDE);
    lv_obj_set_pos(l2, 12, 70);
    for (uint8_t r = 0; r < MODEL_RENAME_ROWS; r++) {
        for (uint8_t c = 0; c < MODEL_RENAME_COLS; c++) {
            const bool sel = (r == s_model_rename_row && c == s_model_rename_col);
            lv_obj_t *key = ui_plain(parent, sel ? UI_COLOR_SEL : UI_COLOR_CARD, 4);
            lv_obj_set_size(key, 26, 24);
            lv_obj_set_pos(key, 9 + c * 28, 94 + r * 28);
            lv_obj_set_style_border_width(key, 1, 0);
            lv_obj_set_style_border_color(key, ui_color(UI_COLOR_BORDER), 0);
            char ch = k_rename_keys[r][c];
            lv_obj_t *kl = ui_text(key, ch == ' ' ? "空" : (char[]){ch, '\0'}, UI_COLOR_TEXT);
            lv_obj_center(kl);
            s_rename_cells[r][c] = key;
        }
    }
}

static void model_rename_move(uint8_t key_id)
{
    uint8_t old_row = s_model_rename_row;
    uint8_t old_col = s_model_rename_col;
    if (key_id == YJC_KEY_DOWN_ID) {
        s_model_rename_row = (uint8_t)((s_model_rename_row + 1u) % MODEL_RENAME_ROWS);
    } else if (key_id == YJC_KEY_UP_ID) {
        s_model_rename_row = (uint8_t)((s_model_rename_row + MODEL_RENAME_ROWS - 1u) % MODEL_RENAME_ROWS);
    } else if (key_id == YJC_KEY_RIGHT_ID) {
        s_model_rename_col = (uint8_t)((s_model_rename_col + 1u) % MODEL_RENAME_COLS);
    } else {
        s_model_rename_col = (uint8_t)((s_model_rename_col + MODEL_RENAME_COLS - 1u) % MODEL_RENAME_COLS);
    }
    ui_row_set_selected(s_rename_cells[old_row][old_col], false);
    ui_row_set_selected(s_rename_cells[s_model_rename_row][s_model_rename_col], true);
}

static void model_rename_append(void)
{
    size_t len = strlen(s_model_rename_buf);
    if (len + 1u < sizeof(s_model_rename_buf)) {
        s_model_rename_buf[len] = k_rename_keys[s_model_rename_row][s_model_rename_col];
        s_model_rename_buf[len + 1u] = '\0';
        model_rename_refresh_name();
    }
}

static void model_rename_delete_char(void)
{
    size_t len = strlen(s_model_rename_buf);
    while (len > 0u && ((unsigned char)s_model_rename_buf[len - 1u] & 0xC0u) == 0x80u) {
        len--;
    }
    if (len > 0u) {
        s_model_rename_buf[len - 1u] = '\0';
        model_rename_refresh_name();
    }
}

static void model_rename_save(void)
{
    /* Y 只保存、不返回；B 只返回、不保存 */
    if (s_model_rename_buf[0] == '\0') {
        return;
    }
    yjc_model_t *m = yjc_model_edit(s_model_sel);
    if (m == NULL) {
        return;
    }
    lv_snprintf(m->name, sizeof(m->name), "%s", s_model_rename_buf);
    if (yjc_model_save() == ESP_OK) {
        log_add("操作: 模型重命名");
    }
}

static bool model_rename_key(uint8_t key_id)
{
    if (key_id == YJC_KEY_DOWN_ID || key_id == YJC_KEY_UP_ID || key_id == YJC_KEY_RIGHT_ID ||
        key_id == YJC_KEY_LEFT_ID) {
        model_rename_move(key_id);
    } else if (key_id == YJC_KEY_A_ID) {
        model_rename_append();
    } else if (key_id == YJC_KEY_X_ID) {
        model_rename_delete_char();
    } else if (key_id == YJC_KEY_Y_ID) {
        model_rename_save();
    } else if (key_id == YJC_KEY_B_ID) {
        s_model_view = 1;
        model_page_build();
    }
    return true;
}

static const char *model_page_navbar_path(void)
{
    switch (s_model_view) {
    case 0u:
        return "/";
    case 1u:
        return "/ 模型列表";
    case 2u:
        return "/ 新建模型";
    case 3u:
        return "/ 模型设置";
    case 4u:
        return "/ 模型列表 / 重命名";
    default:
        return "/";
    }
}

static uint8_t model_page_fill_labels(char labels[8][32])
{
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
    } else {
        for (uint8_t t = 0; t < YJC_TPL_COUNT && n < 8; t++) {
            lv_snprintf(labels[n++], 32, "%s", yjc_model_template_name(t));
        }
    }
    return n;
}

static const lv_image_dsc_t *model_page_row_icon(uint8_t i)
{
    if (s_model_view == 0 && i == 0) {
        return ui_icon_tpl(yjc_model_current()->tpl, false);
    }
    if (s_model_view == 1 && i < yjc_model_count()) {
        return ui_icon_tpl(yjc_model_at(i)->tpl, false);
    }
    if (s_model_view == 2) {
        return ui_icon_tpl(i, false);
    }
    return NULL;
}

static void model_page_row_build(lv_obj_t *parent, uint8_t i, const char *label, bool cur_bound)
{
    lv_obj_t *row = ui_plain(parent, i == s_model_sel ? UI_COLOR_SEL : UI_COLOR_CARD, UI_RADIUS_ROW);
    if (s_model_view == 1 || s_model_view == 2) {
        /* 模板/模型最多 7–8 行，一屏放下：32 高 + 34 步进 */
        lv_obj_set_size(row, 216, 32);
        lv_obj_set_pos(row, 12, 30 + i * 34);
    } else {
        lv_obj_set_size(row, 216, 36);
        lv_obj_set_pos(row, 12, 34 + i * 42);
    }
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_border_color(row, ui_color(UI_COLOR_BORDER), 0);

    int tx = 8;
    const lv_image_dsc_t *ic = model_page_row_icon(i);
    if (ic != NULL) {
        lv_obj_t *im = lv_image_create(row);
        lv_image_set_src(im, ic);
        lv_obj_align(im, LV_ALIGN_LEFT_MID, 2, 0);
        tx = 38;
    }
    lv_obj_t *rl = ui_text(row, label, UI_COLOR_TEXT);
    lv_obj_align(rl, LV_ALIGN_LEFT_MID, tx, 0);
    if (s_model_view == 0 && i == 0) {
        lv_obj_t *v = ui_text(row, cur_bound ? "已绑定" : "未绑定", cur_bound ? UI_VALUE_GUIDE : UI_VALUE_INFO);
        lv_obj_align(v, LV_ALIGN_RIGHT_MID, -8, 0);
    } else {
        lv_obj_t *arrow = ui_text(row, ">", UI_VALUE_ACTION);
        lv_obj_align(arrow, LV_ALIGN_RIGHT_MID, -8, 0);
    }
    s_l2_rows[i] = row;
}

static void model_page_build(void)
{
    memset(s_l2_rows, 0, sizeof(s_l2_rows));
    if (s_level2 != NULL) {
        lv_obj_del(s_level2);
        s_level2 = NULL;
    }
    s_level2 = lv_obj_create(s_page_area);
    lv_obj_remove_style_all(s_level2);
    lv_obj_set_size(s_level2, 240, 300);
    lv_obj_set_style_bg_color(s_level2, ui_color(UI_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(s_level2, LV_OPA_COVER, 0);

    /* 模型管理各级页均显示 NavBar 面包屑（只有线框叶子页 游戏大厅/网络信息 不设） */
    ui_navbar(s_level2, model_page_navbar_path());
    if (s_model_view == 4u) {
        model_rename_build(s_level2);
        return;
    }
    if (s_model_view == 3u) {
        model_settings_build(s_level2);
        return;
    }

    char labels[8][32];
    uint8_t n = model_page_fill_labels(labels);
    s_l2_row_count = n;
    if (s_model_sel >= n) {
        s_model_sel = 0;
    }
    bool cur_bound = (s_model_view == 0) && yjc_model_binding_get(yjc_model_current_index(), NULL);
    for (uint8_t i = 0; i < n; i++) {
        model_page_row_build(s_level2, i, labels[i], cur_bound);
    }
}

static void model_adjust_channel(yjc_model_t *m, uint8_t ch, int dir, int step)
{
    switch (s_model_sel) {
    case 0:
        s_ms_ch = (uint8_t)((ch + 12u + dir) % 12u);
        break;
    case 1:
        m->source[ch] = (uint8_t)((m->source[ch] + 12 + dir) % 12);
        break;
    case 2:
        m->invert[ch] = m->invert[ch] ? 0 : 1;
        break;
    case 3: {
        int v = (int)m->min_us[ch] + dir * 50 * step;
        if (v < 1000) {
            v = 1000;
        }
        if (v >= (int)m->max_us[ch]) {
            v = (int)m->max_us[ch] - 50;
        }
        m->min_us[ch] = (uint16_t)v;
        break;
    }
    case 4: {
        int v = (int)m->max_us[ch] + dir * 50 * step;
        if (v > 2000) {
            v = 2000;
        }
        if (v <= (int)m->min_us[ch]) {
            v = (int)m->min_us[ch] + 50;
        }
        m->max_us[ch] = (uint16_t)v;
        break;
    }
    case 5: {
        int v = (int)m->trim[ch] + dir * 5 * step;
        if (v > 100) {
            v = 100;
        }
        if (v < -100) {
            v = -100;
        }
        m->trim[ch] = (int16_t)v;
        break;
    }
    default: {
        int v = (int)m->expo[ch] + dir * 100 * step;
        if (v < 0) {
            v = 0;
        }
        if (v > 1000) {
            v = 1000;
        }
        m->expo[ch] = (uint16_t)v;
        break;
    }
    }
}

static void model_adjust_failsafe(yjc_model_t *m, uint8_t ch, int dir, int step)
{
    if (s_model_sel == 0u) {
        s_ms_ch = (uint8_t)((ch + 12u + dir) % 12u);
        return;
    }
    int v = (int)m->failsafe_us[ch] + dir * 50 * step;
    if (v < 1000) {
        v = 1000;
    }
    if (v > 2000) {
        v = 2000;
    }
    m->failsafe_us[ch] = (uint16_t)v;
}

static bool model_settings_edit_key(yjc_model_t *m, uint8_t key_id)
{
    if (key_id == YJC_KEY_LEFT_ID || key_id == YJC_KEY_RIGHT_ID) {
        const int dir = (key_id == YJC_KEY_RIGHT_ID) ? 1 : -1;
        const int step = (int)ui_nav_step(); /* 长按加速：满 2s 后 step=10 */
        if (s_ms_tab == 0u) {
            model_adjust_channel(m, s_ms_ch, dir, step);
        } else if (s_ms_tab == 1u) {
            model_adjust_failsafe(m, s_ms_ch, dir, step);
        }
        model_page_build();
        return true;
    }
    if (key_id == YJC_KEY_A_ID || key_id == YJC_KEY_B_ID) {
        s_ms_edit = false;
        (void)yjc_model_save();
        log_add("操作: 模型设置");
        model_page_build();
    }
    return true;
}

static void model_binding_toggle(void)
{
    yjc_link_status_t lks;
    (void)yjc_link_status(&lks);
    if (lks.bind == YJ_LINK_BIND_RUNNING) {
        return;
    }
    if (yjc_model_binding_get(yjc_model_current_index(), NULL)) {
        if (yjc_model_binding_clear(yjc_model_current_index()) == ESP_OK) {
            log_add("操作: 解除绑定");
        }
    } else if (yjc_link_bind_start() == ESP_OK) {
        log_add("操作: 发起绑定");
    }
}

static void model_settings_activate(void)
{
    if (s_ms_tab == 3u) {
        if (s_model_sel == 3u) {
            model_binding_toggle();
        }
        model_page_build();
    } else if ((s_ms_tab == 0u || s_ms_tab == 1u) && model_settings_row_count() > 0u) {
        s_ms_edit = true;
        model_page_build();
    }
}

static bool model_settings_key(uint8_t key_id)
{
    yjc_model_t *m = yjc_model_edit(yjc_model_current_index());
    if (m == NULL) {
        return true;
    }
    if (s_ms_edit) {
        return model_settings_edit_key(m, key_id);
    }
    if (key_id == YJC_KEY_LEFT_ID || key_id == YJC_KEY_RIGHT_ID) {
        s_ms_tab = (uint8_t)((s_ms_tab + (key_id == YJC_KEY_RIGHT_ID ? 1u : 3u)) % 4u);
        s_model_sel = 0;
        model_page_build();
        return true;
    }
    if (key_id == YJC_KEY_UP_ID || key_id == YJC_KEY_DOWN_ID) {
        const uint8_t rows = model_settings_row_count();
        if (rows > 0u) {
            uint8_t old_sel = s_model_sel;
            if (key_id == YJC_KEY_DOWN_ID) {
                s_model_sel = (uint8_t)((s_model_sel + 1u) % rows);
            } else {
                s_model_sel = (uint8_t)((s_model_sel + rows - 1u) % rows);
            }
            model_rows_set_sel(old_sel, s_model_sel);
        }
        return true;
    }
    if (key_id == YJC_KEY_A_ID) {
        model_settings_activate();
        return true;
    }
    if (key_id == YJC_KEY_B_ID) {
        (void)yjc_model_save();
        s_ms_edit = false;
        s_model_view = 0;
        s_model_sel = s_model_back_sel;
        model_page_build();
        return true;
    }
    return true;
}

static void model_rows_set_sel(uint8_t old_sel, uint8_t new_sel)
{
    if (old_sel < 8u) {
        ui_row_set_selected(s_l2_rows[old_sel], false);
    }
    if (new_sel < 8u) {
        ui_row_set_selected(s_l2_rows[new_sel], true);
    }
}

static void model_page_activate(void)
{
    if (s_model_view == 0) {
        if (s_model_sel >= 1u && s_model_sel <= 3u) {
            s_model_back_sel = s_model_sel;
            if (s_model_sel == 1u) {
                s_model_view = 1;
            } else if (s_model_sel == 2u) {
                s_model_view = 2;
            } else {
                s_model_view = 3;
                s_ms_tab = 0;
                s_ms_ch = 0;
                s_ms_edit = false;
            }
            s_model_sel = 0;
            model_page_build();
        }
    } else if (s_model_view == 1) {
        if (s_l2_row_count > 0u) {
            (void)yjc_model_select(s_model_sel);
            log_add("操作: 切换模型");
        }
        s_model_view = 0;
        s_model_sel = s_model_back_sel;
        model_page_build();
    } else if (s_model_view == 2) {
        uint8_t idx = 0;
        if (yjc_model_create((uint8_t)s_model_sel, NULL, &idx) == ESP_OK) {
            log_add("操作: 新建模型");
            (void)yjc_model_select(idx);
            s_model_view = 1;
            s_model_sel = idx < 8 ? idx : 0;
        }
        model_page_build();
    }
}

static void model_list_xy_action(uint8_t key_id)
{
    if (key_id == YJC_KEY_X_ID) {
        if (yjc_model_delete(s_model_sel) == ESP_OK) {
            log_add("操作: 删除模型");
        }
    } else {
        const yjc_model_t *m = yjc_model_at(s_model_sel);
        if (m != NULL) {
            lv_snprintf(s_model_rename_buf, sizeof(s_model_rename_buf), "%s", m->name);
            s_model_rename_row = 0;
            s_model_rename_col = 0;
            s_model_view = 4;
        }
    }
    if (s_model_sel >= yjc_model_count()) {
        s_model_sel = 0;
    }
    model_page_build();
}

/* 模型管理页按键；返回 true 表示已处理 */
static bool model_page_key(uint8_t key_id)
{
    if (s_model_view == 4u) {
        return model_rename_key(key_id);
    }
    if (s_model_view == 3u) {
        return model_settings_key(key_id);
    }
    if (key_id == YJC_KEY_DOWN_ID || key_id == YJC_KEY_UP_ID) {
        if (s_l2_row_count > 0u) {
            uint8_t old_sel = s_model_sel;
            if (key_id == YJC_KEY_DOWN_ID) {
                s_model_sel = (uint8_t)((s_model_sel + 1u) % s_l2_row_count);
            } else {
                s_model_sel = (uint8_t)((s_model_sel + s_l2_row_count - 1u) % s_l2_row_count);
            }
            model_rows_set_sel(old_sel, s_model_sel);
        }
        return true;
    }
    if (key_id == YJC_KEY_A_ID) {
        model_page_activate();
        return true;
    }
    if (s_model_view == 1 && (key_id == YJC_KEY_X_ID || key_id == YJC_KEY_Y_ID)) {
        model_list_xy_action(key_id);
        return true;
    }
    if (key_id == YJC_KEY_B_ID) {
        if (s_model_view != 0) {
            s_model_view = 0;
            s_model_sel = s_model_back_sel;
            model_page_build();
            return true;
        }
        return false; /* 主视图：交给外层返回一级菜单 */
    }
    return true;
}

static void model_page_tick(void)
{
    if (s_model_view == 3u && s_ms_tab == 3u) {
        uint32_t now_s = xTaskGetTickCount() / 1000u;
        if (now_s != s_refresh_s) {
            s_refresh_s = now_s;
            model_page_build();
        }
    }
}

static const char *model_page_hint(void)
{
    if (s_model_view == 4u) {
        return "A 输入  X 删除  Y 保存  B 返回";
    }
    if (s_model_view == 3u) {
        if (s_ms_tab == 3u) {
            return "←→ 页签  ↑↓ 选择  A 执行  B 返回";
        }
        if (s_ms_tab == 2u) {
            return "←→ 页签  B 返回";
        }
        return s_ms_edit ? "←→ 调整  A 确认" : "←→ 页签  ↑↓ 选择  A 编辑  B 返回";
    }
    if (s_model_view == 1u) {
        return "↑↓ A 切换  X 删除  Y 重命名  B 返回";
    }
    return "↑↓ 选择  A 确认  B 返回";
}

static void model_page_enter(void)
{
    s_model_view = 0;
    s_model_sel = 0;
    s_model_back_sel = 0;
    model_page_build();
}

static void model_page_leave(void)
{
    if (s_model_view == 3u) {
        (void)yjc_model_save(); /* 通道/失控值编辑中途离开也落盘 */
    }
}

const ui_page_ops_t model_page_ops = {
    .enter = model_page_enter,
    .on_key = model_page_key,
    .on_tick = model_page_tick,
    .hint = model_page_hint,
    .leave = model_page_leave,
    .modal_key = NULL,
};
