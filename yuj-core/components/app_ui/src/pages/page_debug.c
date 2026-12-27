#include "ui_internal.h"

static lv_obj_t *s_debug;
static lv_obj_t *s_debug_scroll;
static lv_obj_t *s_debug_label;

/* DEBUG 主页日志环形缓冲：最多保留 2 屏（按 Montserrat 10 行高 11px、可见 25 行计 50 行） */
#define DBG_LOG_ENTRIES    32
#define DBG_LOG_LINE_CHARS 112
#define DBG_VISIBLE_LINES  25
#define DBG_LOG_MAX_LINES  (DBG_VISIBLE_LINES * 2)
#define DBG_LOG_COLS       42 /* 224px 宽 Montserrat 10 约 42 字符/行（换行估算） */
static portMUX_TYPE s_dbg_mux = portMUX_INITIALIZER_UNLOCKED;
static char s_dbg_log[DBG_LOG_ENTRIES][DBG_LOG_LINE_CHARS];
static uint8_t s_dbg_log_head;
static uint8_t s_dbg_log_count;
static uint16_t s_dbg_log_lines;
static bool s_dbg_dirty = true;
static vprintf_like_t s_orig_log_vprintf;
static char s_dbg_text[DBG_LOG_ENTRIES * (DBG_LOG_LINE_CHARS + 1)];
static uint16_t dbg_wrapped_lines(const char *s)
{
    size_t len = strlen(s);
    if (len == 0) {
        return 0;
    }
    return (uint16_t)((len + DBG_LOG_COLS - 1u) / DBG_LOG_COLS);
}

static void debug_log_push(const char *line)
{
    size_t len = strcspn(line, "\r\n");
    if (len == 0) {
        return;
    }
    if (len >= DBG_LOG_LINE_CHARS) {
        len = DBG_LOG_LINE_CHARS - 1u;
    }
    char tmp[DBG_LOG_LINE_CHARS];
    memcpy(tmp, line, len);
    tmp[len] = '\0';
    uint16_t wrapped = dbg_wrapped_lines(tmp);

    portENTER_CRITICAL(&s_dbg_mux);
    while (s_dbg_log_count > 0u && s_dbg_log_lines + wrapped > DBG_LOG_MAX_LINES) {
        uint8_t oldest = (uint8_t)((s_dbg_log_head + DBG_LOG_ENTRIES - s_dbg_log_count) % DBG_LOG_ENTRIES);
        uint16_t ol = dbg_wrapped_lines(s_dbg_log[oldest]);
        s_dbg_log_lines = (s_dbg_log_lines > ol) ? (uint16_t)(s_dbg_log_lines - ol) : 0;
        s_dbg_log_count--;
    }
    if (s_dbg_log_count == DBG_LOG_ENTRIES) {
        uint8_t oldest = (uint8_t)((s_dbg_log_head + DBG_LOG_ENTRIES - s_dbg_log_count) % DBG_LOG_ENTRIES);
        uint16_t ol = dbg_wrapped_lines(s_dbg_log[oldest]);
        s_dbg_log_lines = (s_dbg_log_lines > ol) ? (uint16_t)(s_dbg_log_lines - ol) : 0;
        s_dbg_log_count--;
    }
    uint8_t slot = s_dbg_log_head;
    memcpy(s_dbg_log[slot], tmp, len + 1u);
    s_dbg_log_head = (uint8_t)((s_dbg_log_head + 1u) % DBG_LOG_ENTRIES);
    s_dbg_log_count++;
    s_dbg_log_lines = (uint16_t)(s_dbg_log_lines + wrapped);
    s_dbg_dirty = true;
    portEXIT_CRITICAL(&s_dbg_mux);
}

static int debug_log_vprintf(const char *fmt, va_list args)
{
    char buf[160];
    va_list copy;
    va_copy(copy, args);
    int n = vsnprintf(buf, sizeof(buf), fmt, copy);
    va_end(copy);
    if (n > 0) {
        debug_log_push(buf);
    }
    return s_orig_log_vprintf != NULL ? s_orig_log_vprintf(fmt, args) : vprintf(fmt, args);
}

void debug_page_build(lv_obj_t *parent)
{
    s_debug = lv_obj_create(parent);
    lv_obj_remove_style_all(s_debug);
    lv_obj_set_size(s_debug, 240, 300);
    lv_obj_set_pos(s_debug, 0, 0);
    lv_obj_set_style_bg_color(s_debug, ui_color(UI_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(s_debug, LV_OPA_COVER, 0);

    s_debug_scroll = lv_obj_create(s_debug);
    lv_obj_remove_style_all(s_debug_scroll);
    lv_obj_set_size(s_debug_scroll, 224, 276);
    lv_obj_set_pos(s_debug_scroll, 6, 4);
    lv_obj_set_style_bg_color(s_debug_scroll, ui_color(UI_COLOR_BG), 0);
    lv_obj_set_style_bg_opa(s_debug_scroll, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(s_debug_scroll, 0, 0);
    lv_obj_set_scroll_dir(s_debug_scroll, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_debug_scroll, LV_SCROLLBAR_MODE_OFF);

    s_debug_label = lv_label_create(s_debug_scroll);
    lv_label_set_long_mode(s_debug_label, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(s_debug_label, 224);
    lv_obj_set_style_text_font(s_debug_label, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(s_debug_label, ui_color(UI_COLOR_TEXT2), 0);
    lv_label_set_text(s_debug_label, "");
}

void debug_page_refresh(void)
{
    if (!s_dbg_dirty || s_debug_label == NULL) {
        return;
    }
    portENTER_CRITICAL(&s_dbg_mux);
    size_t pos = 0;
    uint8_t count = s_dbg_log_count;
    uint8_t oldest = (uint8_t)((s_dbg_log_head + DBG_LOG_ENTRIES - count) % DBG_LOG_ENTRIES);
    for (uint8_t i = 0; i < count; i++) {
        const char *ln = s_dbg_log[(oldest + i) % DBG_LOG_ENTRIES];
        size_t len = strlen(ln);
        if (pos + len + 2u >= sizeof(s_dbg_text)) {
            break;
        }
        memcpy(&s_dbg_text[pos], ln, len);
        pos += len;
        s_dbg_text[pos++] = '\n';
    }
    s_dbg_text[pos] = '\0';
    s_dbg_dirty = false;
    portEXIT_CRITICAL(&s_dbg_mux);

    lv_label_set_text(s_debug_label, s_dbg_text);
    lv_obj_update_layout(s_debug_scroll);
    lv_obj_scroll_to_y(s_debug_scroll, 100000, LV_ANIM_OFF);
}

void debug_page_set_visible(bool visible)
{
    if (s_debug != NULL) {
        lv_obj_set_hidden(s_debug, !visible);
    }
}

void debug_page_scroll(int32_t dy)
{
    if (s_debug_scroll != NULL) {
        lv_obj_scroll_by(s_debug_scroll, 0, dy, LV_ANIM_OFF);
    }
}

void debug_page_log_init(void)
{
    if (s_orig_log_vprintf == NULL) {
        s_orig_log_vprintf = esp_log_set_vprintf(debug_log_vprintf);
    }
}
