#include "ui_internal.h"
/* 拨杆物理布局 2-3-3-2（左→右）：LEV1/LEV4 为 2 档，LEV2/LEV3 为 3 档 */
static const bool k_lev_2pos[4] = {true, false, false, true};
static lv_obj_t *s_main_a;
static lv_obj_t *s_main_b;
/* A 页控件 */
static lv_obj_t *s_lev_thumb[4];
static lv_obj_t *s_knob_arc[2];
static lv_obj_t *s_knob_needle[2];
static lv_point_precise_t s_knob_pts[2][2];
static lv_obj_t *s_stick_dot[2];
static lv_obj_t *s_model_lbl;
static lv_obj_t *s_link_lbl;
static lv_obj_t *s_bind_lbl;
static lv_obj_t *s_model_img;

/* B 页控件 */
static lv_obj_t *s_lq_arc[2];
static lv_obj_t *s_lq_lbl[2];
static lv_obj_t *s_v_lbl;
static lv_obj_t *s_ch_bar[12];
static lv_obj_t *s_ch_lbl[12];

static void knob_set(int i, int v)
{
    lv_arc_set_value(s_knob_arc[i], v);
    const float rad = (135.0f + (float)v * 2.7f) * (float)M_PI / 180.0f;
    s_knob_pts[i][0].x = 21;
    s_knob_pts[i][0].y = 21;
    s_knob_pts[i][1].x = 21 + (int32_t)lroundf(17.5f * cosf(rad));
    s_knob_pts[i][1].y = 21 + (int32_t)lroundf(17.5f * sinf(rad));
    lv_line_set_points(s_knob_needle[i], s_knob_pts[i], 2);
}

static void main_a_build_levers(void)
{
    /* 拨杆 4 列（2-3-3-2）：20×44 圆角矩形轨道 + 分档横杠 + 14×8 滑块（线框 A 页） */
    static const int lev_x[4] = {24, 68, 148, 192};
    for (int i = 0; i < 4; i++) {
        lv_obj_t *track = ui_plain(s_main_a, UI_COLOR_BORDER, 4);
        lv_obj_set_size(track, 20, 44);
        lv_obj_set_pos(track, lev_x[i], 10);
        if (k_lev_2pos[i]) {
            /* 2 档：中间 1 条横杠 */
            lv_obj_t *tick = ui_plain(track, UI_COLOR_TEXT2, 0);
            lv_obj_set_size(tick, 12, 1);
            lv_obj_set_pos(tick, 4, 22);
        } else {
            /* 3 档：2 条横杠分出三段 */
            for (int t = 0; t < 2; t++) {
                lv_obj_t *tick = ui_plain(track, UI_COLOR_TEXT2, 0);
                lv_obj_set_size(tick, 12, 1);
                lv_obj_set_pos(tick, 4, 14 + t * 16);
            }
        }
        s_lev_thumb[i] = ui_plain(track, UI_COLOR_ACCENT, 2);
        lv_obj_set_size(s_lev_thumb[i], 14, 8);
        lv_obj_set_pos(s_lev_thumb[i], 3, 3);
    }
}

static void main_a_build_knobs(void)
{
    /* 旋钮：42×42 圆环 + 蓝色弧 + 白色指针 + 中心点（无线框数字标签） */
    for (int i = 0; i < 2; i++) {
        const int kx = i == 0 ? 18 : 180;
        const int ky = 72;
        lv_obj_t *ring = ui_plain(s_main_a, UI_COLOR_BG, 21);
        lv_obj_set_size(ring, 42, 42);
        lv_obj_set_pos(ring, kx, ky);
        lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(ring, 2, 0);
        lv_obj_set_style_border_color(ring, ui_color(UI_COLOR_RING), 0);

        s_knob_arc[i] = lv_arc_create(s_main_a);
        lv_obj_set_size(s_knob_arc[i], 42, 42);
        lv_obj_set_pos(s_knob_arc[i], kx, ky);
        lv_arc_set_range(s_knob_arc[i], 0, 100);
        lv_arc_set_bg_angles(s_knob_arc[i], 135, 405);
        lv_obj_set_style_arc_opa(s_knob_arc[i], LV_OPA_TRANSP, LV_PART_MAIN);
        lv_obj_set_style_arc_width(s_knob_arc[i], 2, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(s_knob_arc[i], ui_color(UI_COLOR_ACCENT), LV_PART_INDICATOR);
        lv_obj_set_style_opa(s_knob_arc[i], LV_OPA_TRANSP, LV_PART_KNOB);

        s_knob_needle[i] = lv_line_create(s_main_a);
        lv_obj_set_size(s_knob_needle[i], 42, 42);
        lv_obj_set_pos(s_knob_needle[i], kx, ky);
        lv_obj_set_style_line_width(s_knob_needle[i], 2, 0);
        lv_obj_set_style_line_color(s_knob_needle[i], ui_color(UI_COLOR_TEXT), 0);

        lv_obj_t *dot = ui_plain(s_main_a, UI_COLOR_TEXT, 2);
        lv_obj_set_size(dot, 4, 4);
        lv_obj_set_pos(dot, kx + 19, ky + 19);
        knob_set(i, 0);
    }
}

static void main_a_build_summary(void)
{
    /* 模型头像（模板图标 64，按当前模型模板取） */
    s_model_img = lv_image_create(s_main_a);
    lv_image_set_src(s_model_img, ui_icon_tpl(yjc_model_current()->tpl, true));
    lv_obj_set_pos(s_model_img, 88, 55);
    lv_obj_set_style_bg_opa(s_model_img, LV_OPA_TRANSP, 0);

    /* 模型与链路摘要：定宽整行居中，随文本长度自适应居中 */
    s_model_lbl = ui_text(s_main_a, "轮式车 车01", UI_COLOR_TEXT);
    lv_obj_set_width(s_model_lbl, 240);
    lv_obj_set_style_text_align(s_model_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(s_model_lbl, 0, 119);
    s_link_lbl = ui_text(s_main_a, "在线 --", UI_VALUE_GUIDE);
    lv_obj_set_width(s_link_lbl, 240);
    lv_obj_set_style_text_align(s_link_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(s_link_lbl, 0, 135);
    /* 绑定状态（仅展示；发起/解除绑定在 系统设置/模型设置 入口操作，避免 A 页误触） */
    s_bind_lbl = ui_text(s_main_a, "未绑定", UI_VALUE_INFO);
    lv_obj_set_width(s_bind_lbl, 240);
    lv_obj_set_style_text_align(s_bind_lbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(s_bind_lbl, 0, 157);
}

static void main_a_build_sticks(void)
{
    /* 摇杆：80×80 方形框 + 中心十字 + 8×8 蓝点（线框 A 页） */
    for (int i = 0; i < 2; i++) {
        const int bx = i == 0 ? 24 : 135;
        const int by = 183;
        lv_obj_t *box = ui_plain(s_main_a, UI_COLOR_BG, 0);
        lv_obj_set_size(box, 80, 80);
        lv_obj_set_pos(box, bx, by);
        lv_obj_set_style_bg_opa(box, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(box, 2, 0);
        lv_obj_set_style_border_color(box, ui_color(UI_COLOR_RING), 0);

        lv_obj_t *ch = ui_plain(s_main_a, UI_COLOR_RING, 0);
        lv_obj_set_size(ch, 20, 1);
        lv_obj_set_pos(ch, bx + 30, by + 39);
        lv_obj_t *cv = ui_plain(s_main_a, UI_COLOR_RING, 0);
        lv_obj_set_size(cv, 1, 20);
        lv_obj_set_pos(cv, bx + 39, by + 30);

        s_stick_dot[i] = ui_plain(s_main_a, UI_COLOR_ACCENT, 50);
        lv_obj_set_size(s_stick_dot[i], 8, 8);
        lv_obj_set_pos(s_stick_dot[i], bx + 36, by + 36);
    }
}

static void main_a_build(lv_obj_t *parent)
{
    s_main_a = lv_obj_create(parent);
    lv_obj_remove_style_all(s_main_a);
    lv_obj_set_size(s_main_a, 240, 300);
    lv_obj_set_pos(s_main_a, 0, 0);
    lv_obj_set_style_bg_color(s_main_a, ui_color(UI_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(s_main_a, LV_OPA_COVER, 0);

    main_a_build_levers();
    main_a_build_knobs();
    main_a_build_summary();
    main_a_build_sticks();
}

static void main_b_build(lv_obj_t *parent)
{
    s_main_b = lv_obj_create(parent);
    lv_obj_remove_style_all(s_main_b);
    lv_obj_set_size(s_main_b, 240, 300);
    lv_obj_set_pos(s_main_b, 0, 0);
    lv_obj_set_style_bg_color(s_main_b, ui_color(UI_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(s_main_b, LV_OPA_COVER, 0);

    /* LQ 双环：70×70 灰环 + 绿色进度弧 + 环内百分比/下行·上行（线框 B 页） */
    static const char *lq_sub[2] = {"下行", "上行"};
    for (int i = 0; i < 2; i++) {
        const int rx = 38 + i * 94;
        lv_obj_t *ring = ui_plain(s_main_b, UI_COLOR_BG, 35);
        lv_obj_set_size(ring, 70, 70);
        lv_obj_set_pos(ring, rx, 19);
        lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(ring, 5, 0);
        lv_obj_set_style_border_color(ring, ui_color(UI_COLOR_RING), 0);

        s_lq_arc[i] = lv_arc_create(s_main_b);
        lv_obj_set_size(s_lq_arc[i], 62, 62);
        lv_obj_set_pos(s_lq_arc[i], rx + 4, 23);
        lv_arc_set_range(s_lq_arc[i], 0, 100);
        lv_arc_set_bg_angles(s_lq_arc[i], 135, 405);
        lv_obj_set_style_arc_opa(s_lq_arc[i], LV_OPA_TRANSP, LV_PART_MAIN);
        lv_obj_set_style_arc_width(s_lq_arc[i], 4, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(s_lq_arc[i], ui_color(UI_COLOR_GREEN), LV_PART_INDICATOR);
        lv_obj_set_style_opa(s_lq_arc[i], LV_OPA_TRANSP, LV_PART_KNOB);

        s_lq_lbl[i] = ui_text(s_main_b, "0%", UI_COLOR_TEXT);
        lv_obj_set_style_text_font(s_lq_lbl[i], UI_FONT_TITLE, 0);
        lv_obj_set_width(s_lq_lbl[i], 74);
        lv_obj_set_style_text_align(s_lq_lbl[i], LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(s_lq_lbl[i], rx - 2, 34);

        lv_obj_t *sub = ui_text(s_main_b, lq_sub[i], UI_COLOR_TEXT2);
        lv_obj_set_width(sub, 74);
        lv_obj_set_style_text_align(sub, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(sub, rx - 2, 55);
    }
    s_v_lbl = ui_text(s_main_b, "电压 TX -- RX --", UI_COLOR_TEXT);
    lv_obj_set_pos(s_v_lbl, 12, 92);

    /* 通道条：按模板通道数动态展示（两列布局，编号 1..N） */
    for (int i = 0; i < 12; i++) {
        char num[4];
        lv_snprintf(num, sizeof(num), "%d", i + 1);
        s_ch_lbl[i] = ui_text(s_main_b, num, UI_COLOR_TEXT2);

        lv_obj_t *bar = lv_bar_create(s_main_b);
        lv_obj_set_size(bar, 80, 6);
        lv_bar_set_range(bar, 1000, 2000);
        lv_bar_set_value(bar, 1500, LV_ANIM_OFF);
        lv_obj_set_style_bg_color(bar, ui_color(UI_COLOR_BORDER), LV_PART_MAIN);
        lv_obj_set_style_bg_color(bar, ui_color(UI_COLOR_ACCENT), LV_PART_INDICATOR);
        s_ch_bar[i] = bar;
    }
}

/* 按通道数重排 B 页通道块：前 ceil(n/2) 在左列，其余在右列；未用通道隐藏 */
static void main_b_layout_channels(uint8_t n)
{
    if (n < 1u) {
        n = 1u;
    }
    if (n > YJC_MODEL_CHANNELS) {
        n = (uint8_t)YJC_MODEL_CHANNELS;
    }
    const uint8_t left = (uint8_t)((n + 1u) / 2u);
    for (uint8_t i = 0; i < YJC_MODEL_CHANNELS; i++) {
        if (i < n) {
            const uint8_t col = (i < left) ? 0u : 1u;
            const uint8_t row = (i < left) ? i : (uint8_t)(i - left);
            const int by = 124 + row * 19;
            lv_obj_set_pos(s_ch_lbl[i], col * 114 + 12, by - 5);
            lv_obj_set_pos(s_ch_bar[i], col * 114 + 28, by);
            lv_obj_set_hidden(s_ch_lbl[i], false);
            lv_obj_set_hidden(s_ch_bar[i], false);
        } else {
            lv_obj_set_hidden(s_ch_lbl[i], true);
            lv_obj_set_hidden(s_ch_bar[i], true);
        }
    }
}

void page_main_build(lv_obj_t *parent)
{
    main_a_build(parent);
    main_b_build(parent);
}

void page_main_set_mode(ui_mode_t mode)
{
    lv_obj_set_hidden(s_main_a, mode != MODE_MAIN_A);
    lv_obj_set_hidden(s_main_b, mode != MODE_MAIN_B);
}

static void main_a_refresh_bind(const yjc_link_status_t *lk)
{
    /* 绑定状态：与模型设置→绑定页同源；A 页只显示状态，n/5 轮次在绑定页显示 */
    char btxt[24];
    uint32_t bcol = UI_VALUE_INFO;
    yjc_model_binding_t bnd;
    bool bound = yjc_model_binding_get(yjc_model_current_index(), &bnd);
    if (lk->bind == YJ_LINK_BIND_RUNNING) {
        lv_snprintf(btxt, sizeof(btxt), "绑定中");
        bcol = UI_VALUE_ACTION;
    } else if (lk->bind == YJ_LINK_BIND_TIMEOUT || lk->bind == YJ_LINK_BIND_ERROR) {
        lv_snprintf(btxt, sizeof(btxt), "绑定失败");
        bcol = UI_VALUE_ERROR;
    } else if (bound) {
        lv_snprintf(btxt, sizeof(btxt), "已绑定");
        bcol = UI_VALUE_GUIDE;
    } else {
        lv_snprintf(btxt, sizeof(btxt), "未绑定");
        bcol = UI_VALUE_INFO;
    }
    ui_text_update(s_bind_lbl, btxt);
    lv_color_t bcol_c = ui_color(bcol);
    if (!lv_color_eq(lv_obj_get_style_text_color(s_bind_lbl, 0), bcol_c)) {
        lv_obj_set_style_text_color(s_bind_lbl, bcol_c, 0);
    }
}

static void main_a_refresh_controls(const yjc_input_snapshot_t *in)
{
    for (int i = 0; i < 4; i++) {
        /* 快照语义：+1 = 上、0 = 中、-1 = 下；滑块 y 相对轨道 3/18/32 */
        int ty;
        if (k_lev_2pos[i]) {
            ty = (in->switches[i] < 0) ? 32 : 3;
        } else {
            int pos = 1 - in->switches[i];
            ty = pos == 0 ? 3 : (pos == 1 ? 18 : 32);
        }
        if (lv_obj_get_y(s_lev_thumb[i]) != ty) {
            lv_obj_set_pos(s_lev_thumb[i], 3, ty);
        }
    }
    for (int i = 0; i < 2; i++) {
        /* 旋钮 0..1000 → 0..100（四舍五入，端点抖动不会在 99/100 间跳） */
        int v = (in->axes[YJC_AXIS_KNOB_L + i] + 5) / 10;
        if (lv_arc_get_value(s_knob_arc[i]) != v) {
            knob_set(i, v);
        }
    }
    int x0 = in->axes[0] * 32 / 1000;
    int y0 = -in->axes[1] * 32 / 1000; /* 轴 Y 上正下负，屏幕坐标向下为正 */
    int x1 = in->axes[2] * 32 / 1000;
    int y1 = -in->axes[3] * 32 / 1000;
    int nx[2] = {24 + 36 + x0, 135 + 36 + x1};
    int ny[2] = {183 + 36 + y0, 183 + 36 + y1};
    for (int i = 0; i < 2; i++) {
        if (lv_obj_get_x(s_stick_dot[i]) != nx[i] || lv_obj_get_y(s_stick_dot[i]) != ny[i]) {
            lv_obj_set_pos(s_stick_dot[i], nx[i], ny[i]);
        }
    }
}

static void main_a_refresh(const yjc_input_snapshot_t *in, const yjc_link_status_t *lk)
{
    static uint8_t s_tpl_shown = 0xFF;
    const yjc_model_t *cur = yjc_model_current();
    if (cur->tpl != s_tpl_shown) {
        s_tpl_shown = cur->tpl;
        lv_image_set_src(s_model_img, ui_icon_tpl(cur->tpl, true));
    }
    ui_text_update(s_model_lbl, cur->name);
    ui_text_update(s_link_lbl, lk->up ? "在线" : "搜索");
    lv_color_t lk_col = ui_color(lk->up ? UI_VALUE_GUIDE : UI_VALUE_INFO);
    if (!lv_color_eq(lv_obj_get_style_text_color(s_link_lbl, 0), lk_col)) {
        lv_obj_set_style_text_color(s_link_lbl, lk_col, 0);
    }
    main_a_refresh_bind(lk);
    main_a_refresh_controls(in);
}

static void main_b_refresh(const yjc_power_snapshot_t *pw, const yjc_link_status_t *lk)
{
    static uint8_t s_b_tpl_shown = 0xFF;
    const yjc_model_t *cur = yjc_model_current();
    if (cur->tpl != s_b_tpl_shown) {
        s_b_tpl_shown = cur->tpl;
        main_b_layout_channels(yjc_model_template_channel_count(cur->tpl));
    }
    const uint8_t lq[2] = {lk->lq_down, lk->lq_up};
    for (int i = 0; i < 2; i++) {
        if (lv_arc_get_value(s_lq_arc[i]) != (int32_t)lq[i]) {
            lv_arc_set_value(s_lq_arc[i], (int32_t)lq[i]);
        }
        char lb[8];
        lv_snprintf(lb, sizeof(lb), "%u%%", (unsigned)lq[i]);
        ui_text_update(s_lq_lbl[i], lb);
    }
    char b[32];
    unsigned tx_v = pw->mv_est / 1000u;
    unsigned tx_cv = (pw->mv_est % 1000u) / 10u;
    if (lk->batt_cv > 0u) {
        lv_snprintf(b, sizeof(b), "电压 TX %u.%02uV RX %u.%02uV", tx_v, tx_cv, (unsigned)(lk->batt_cv / 100u),
                    (unsigned)(lk->batt_cv % 100u));
    } else {
        lv_snprintf(b, sizeof(b), "电压 TX %u.%02uV RX --", tx_v, tx_cv);
    }
    ui_text_update(s_v_lbl, b);
    uint16_t ch[YJC_MODEL_CHANNELS];
    if (yjc_model_apply_channels(ch)) {
        for (int i = 0; i < 12; i++) {
            if (lv_bar_get_value(s_ch_bar[i]) != ch[i]) {
                lv_bar_set_value(s_ch_bar[i], ch[i], LV_ANIM_OFF);
            }
        }
    }
}

void page_main_refresh(ui_mode_t mode, const yjc_input_snapshot_t *in, const yjc_power_snapshot_t *pw,
                       const yjc_link_status_t *lk)
{
    if (mode == MODE_MAIN_A) {
        main_a_refresh(in, lk);
    } else if (mode == MODE_MAIN_B) {
        main_b_refresh(pw, lk);
    }
}
