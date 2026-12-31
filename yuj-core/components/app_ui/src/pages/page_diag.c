#include "ui_internal.h"

typedef struct {
    char label[24];
    char value[40];
} diag_kv_t;

static void diag_kv_set(diag_kv_t *kv, uint8_t *n, uint8_t max, const char *label, const char *value)
{
    if (*n >= max) {
        return;
    }
    lv_snprintf(kv[*n].label, sizeof(kv[*n].label), "%s", label);
    lv_snprintf(kv[*n].value, sizeof(kv[*n].value), "%s", value);
    (*n)++;
}

static const char *const k_diag_group_names[DIAG_GROUP_COUNT] = {"输入", "显示与反馈", "传感与电源", "通信与存储"};
const diag_dev_meta_t k_diag_devs[DIAG_DEV_COUNT] = {
    {0, "摇杆", true},     {0, "旋钮", true},         {0, "拨杆", false},     {0, "按键矩阵", false},
    {1, "显示屏", false},  {1, "LOGO RGB 灯", false}, {1, "喇叭", false},     {1, "震动电机", false},
    {2, "MPU6050", true},  {2, "电池采样", true},     {2, "充电状态", false}, {3, "NVS", false},
    {3, "TCA9555", false}, {3, "ADS7828", false},     {3, "nRF24", false},
};
const char *const k_diag_axis_names[YJC_AXIS_COUNT] = {"左X", "左Y", "右X", "右Y", "左旋钮", "右旋钮"};
static const uint32_t k_diag_rgb_colors[5] = {0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF, 0x000000};
static const char *const k_diag_rgb_names[5] = {"红", "绿", "蓝", "白", "灭"};

uint8_t s_diag_state;
uint8_t s_diag_sel;        /* 设备列表焦点 */
uint8_t s_diag_item;       /* 当前设备 */
uint8_t s_diag_detail_sel; /* 0 检测 1 校准 */
lv_obj_t *s_diag_scroll;
static lv_obj_t *s_diag_rows[DIAG_DEV_COUNT];
static int16_t s_diag_row_y[DIAG_DEV_COUNT];
static lv_obj_t *s_diag_detail_rows[2];
static lv_obj_t *s_diag_val[8];
static uint8_t s_diag_kv_n;
static yjc_diag_i2c_t s_diag_i2c;
static bool s_diag_i2c_valid;
static esp_err_t s_diag_nvs_read_err = ESP_FAIL;
static bool s_diag_nvs_read_valid;
esp_err_t s_diag_nvs_err = ESP_FAIL;
bool s_diag_nvs_tested;
static esp_err_t s_diag_rf_err = ESP_FAIL;
static uint8_t s_diag_rf_status;
static uint8_t s_diag_rf_config;
static bool s_diag_rf_valid;
static uint8_t s_diag_rgb_idx;
bool s_diag_rgb_active;
static uint8_t s_diag_mpu_who;
static int16_t s_diag_mpu_accel[3];
static int16_t s_diag_mpu_off[3];
static bool s_diag_mpu_off_valid;
static esp_err_t s_diag_mpu_err = ESP_FAIL;
static bool s_diag_mpu_valid;
uint32_t s_diag_last_ms;
static uint32_t s_diag_slow_ms;

static uint32_t diag_value_color(const char *value)
{
    if (strstr(value, "失败") != NULL || strstr(value, "异常") != NULL || strstr(value, "故障") != NULL ||
        strstr(value, "无效") != NULL || strstr(value, "低电") != NULL || strcmp(value, "FAIL") == 0 ||
        strcmp(value, "NO ACK") == 0) {
        return UI_VALUE_ERROR;
    }
    if (strcmp(value, "正常") == 0 || strcmp(value, "已校准") == 0 || strcmp(value, "在线") == 0 ||
        strcmp(value, "PASS") == 0 || strcmp(value, "ACK") == 0 || strcmp(value, "充满") == 0) {
        return UI_VALUE_GUIDE;
    }
    if (strcmp(value, "测试中") == 0 || strcmp(value, "慢充") == 0 || strcmp(value, "快充") == 0) {
        return UI_VALUE_ACTION;
    }
    return UI_VALUE_INFO;
}

static void diag_set_value(lv_obj_t *label, const char *value)
{
    ui_text_update(label, value);
    lv_obj_set_style_text_color(label, ui_color(diag_value_color(value)), 0);
}

lv_obj_t *diag_value_label(lv_obj_t *parent, int y, const char *label)
{
    lv_obj_t *row = ui_plain(parent, UI_COLOR_CARD, UI_RADIUS_ROW);
    lv_obj_set_size(row, 216, 26);
    lv_obj_set_pos(row, 12, y);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_border_color(row, ui_color(UI_COLOR_BORDER), 0);
    lv_obj_t *rl = ui_text(row, label, UI_COLOR_TEXT);
    lv_obj_align(rl, LV_ALIGN_LEFT_MID, 8, 0);
    lv_obj_t *vl = ui_text(row, "--", UI_VALUE_INFO);
    lv_obj_align(vl, LV_ALIGN_RIGHT_MID, -8, 0);
    return vl;
}

void fmt_scale(char *buf, size_t n, int32_t q16)
{
    int32_t ip = q16 / 65536;
    int32_t frac = (int32_t)(((int64_t)(q16 % 65536) * 10000 + 32768) / 65536);
    lv_snprintf(buf, n, "%d.%04d", (int)ip, (int)frac);
}

static const char *charge_name(yjc_charge_state_t c)
{
    switch (c) {
    case YJC_CHARGE_SLOW:
        return "慢充";
    case YJC_CHARGE_FAST:
        return "快充";
    case YJC_CHARGE_FULL:
        return "充满";
    case YJC_CHARGE_FAULT:
        return "故障";
    default:
        return "无";
    }
}

static const char *switch_name(int8_t v)
{
    return v < 0 ? "下" : (v > 0 ? "上" : "中");
}

void diag_probe_all(void)
{
    s_diag_i2c_valid = (yjc_diag_i2c_probe(&s_diag_i2c) == ESP_OK);
    s_diag_nvs_read_err = yjc_diag_nvs_read_check();
    s_diag_nvs_read_valid = true;
    s_diag_rf_err = yjc_diag_radio_probe(&s_diag_rf_status, &s_diag_rf_config);
    s_diag_rf_valid = true;
    (void)yjc_diag_mpu_cal_load(s_diag_mpu_off, &s_diag_mpu_off_valid);
}

static void diag_mpu_refresh(void)
{
    int16_t acc[3] = {0};
    uint8_t who = 0;
    s_diag_mpu_err = yjc_diag_mpu_read(&who, acc);
    s_diag_mpu_who = who;
    for (int i = 0; i < 3; i++) {
        s_diag_mpu_accel[i] = acc[i];
    }
    s_diag_mpu_valid = (s_diag_mpu_err == ESP_OK);
    (void)yjc_diag_mpu_cal_load(s_diag_mpu_off, &s_diag_mpu_off_valid);
}

static void diag_slow_refresh(uint8_t item)
{
    if (item == DIAG_DEV_MPU) {
        diag_mpu_refresh();
    } else if (item == DIAG_DEV_TCA || item == DIAG_DEV_ADS) {
        s_diag_i2c_valid = (yjc_diag_i2c_probe(&s_diag_i2c) == ESP_OK);
    } else if (item == DIAG_DEV_NVS) {
        s_diag_nvs_read_err = yjc_diag_nvs_read_check();
        s_diag_nvs_read_valid = true;
    } else if (item == DIAG_DEV_RF) {
        s_diag_rf_err = yjc_diag_radio_probe(&s_diag_rf_status, &s_diag_rf_config);
        s_diag_rf_valid = true;
    }
}

static diag_status_t diag_device_status(uint8_t dev)
{
    yjc_input_snapshot_t in;
    yjc_power_snapshot_t pw;
    switch (dev) {
    case DIAG_DEV_STICKS:
    case DIAG_DEV_KNOBS:
    case DIAG_DEV_SWITCHES:
    case DIAG_DEV_KEYS:
        return (yjc_input_snapshot(&in) && yjc_input_healthy()) ? DIAG_ST_NORMAL : DIAG_ST_ABNORMAL;
    case DIAG_DEV_DISPLAY:
    case DIAG_DEV_RGB:
    case DIAG_DEV_SPEAKER:
    case DIAG_DEV_MOTOR:
        return DIAG_ST_UNKNOWN; /* 执行器无回执，需人工测试 */
    case DIAG_DEV_MPU:
        return s_diag_i2c.mpu6050_ack ? DIAG_ST_NORMAL : DIAG_ST_ABNORMAL;
    case DIAG_DEV_BATTERY:
    case DIAG_DEV_CHARGE:
        return yjc_power_snapshot(&pw) ? DIAG_ST_NORMAL : DIAG_ST_ABNORMAL;
    case DIAG_DEV_NVS:
        return !s_diag_nvs_read_valid ? DIAG_ST_UNKNOWN
                                      : (s_diag_nvs_read_err == ESP_OK ? DIAG_ST_NORMAL : DIAG_ST_ABNORMAL);
    case DIAG_DEV_TCA:
        return (s_diag_i2c.i2c1_ok && s_diag_i2c.tca1_ack && s_diag_i2c.tca2_ack) ? DIAG_ST_NORMAL : DIAG_ST_ABNORMAL;
    case DIAG_DEV_ADS:
        return (s_diag_i2c.i2c0_ok && s_diag_i2c.ads7828_ack) ? DIAG_ST_NORMAL : DIAG_ST_ABNORMAL;
    case DIAG_DEV_RF:
        return !s_diag_rf_valid ? DIAG_ST_UNKNOWN : (s_diag_rf_err == ESP_OK ? DIAG_ST_NORMAL : DIAG_ST_ABNORMAL);
    default:
        return DIAG_ST_UNKNOWN;
    }
}

static const char *diag_status_str(diag_status_t st)
{
    switch (st) {
    case DIAG_ST_NORMAL:
        return "正常";
    case DIAG_ST_ABNORMAL:
        return "异常";
    default:
        return "未检测";
    }
}

static uint32_t diag_status_color(diag_status_t st)
{
    if (st == DIAG_ST_ABNORMAL) {
        return UI_COLOR_RED;
    }
    if (st == DIAG_ST_NORMAL) {
        return UI_COLOR_GREEN;
    }
    return UI_COLOR_TEXT2;
}

static void diag_cal_status(uint8_t dev, char *buf, size_t n)
{
    switch (dev) {
    case DIAG_DEV_STICKS:
    case DIAG_DEV_KNOBS:
        lv_snprintf(buf, n, "%s", yjc_input_calib_is_saved() ? "已校准" : "未校准");
        break;
    case DIAG_DEV_MPU: {
        int16_t off[3];
        bool valid = false;
        (void)yjc_diag_mpu_cal_load(off, &valid);
        lv_snprintf(buf, n, "%s", valid ? "已校准" : "未校准");
        break;
    }
    case DIAG_DEV_BATTERY:
        lv_snprintf(buf, n, "%s", yjc_power_bat_cal_is_saved() ? "已校准" : "默认系数");
        break;
    default:
        lv_snprintf(buf, n, "—");
        break;
    }
}

static uint8_t diag_collect_axes(uint8_t dev, const yjc_input_snapshot_t *in, diag_kv_t *kv, uint8_t max, bool in_ok,
                                 const char *st)
{
    uint8_t n = 0;
    char b[40];
    uint16_t raw[YJC_AXIS_COUNT] = {0};
    yjc_input_get_raw_axes(raw);
    const bool sticks = (dev == DIAG_DEV_STICKS);
    const uint8_t count = sticks ? 4u : 2u;
    const uint8_t first = sticks ? 0u : (uint8_t)YJC_AXIS_KNOB_L;
    for (uint8_t i = 0; i < count; i++) {
        uint8_t ax = (uint8_t)(first + i);
        if (in_ok) {
            if (sticks) {
                lv_snprintf(b, sizeof(b), "%+d/%u", in->axes[ax], (unsigned)raw[ax]);
            } else {
                lv_snprintf(b, sizeof(b), "%d/%u", in->axes[ax], (unsigned)raw[ax]);
            }
        } else {
            lv_snprintf(b, sizeof(b), "--");
        }
        diag_kv_set(kv, &n, max, k_diag_axis_names[ax], b);
    }
    diag_kv_set(kv, &n, max, "状态", st);
    return n;
}

static uint8_t diag_collect_switches(const yjc_input_snapshot_t *in, diag_kv_t *kv, uint8_t max, bool in_ok,
                                     const char *st)
{
    uint8_t n = 0;
    char b[40];
    for (uint8_t i = 0; i < YJC_SWITCH_COUNT; i++) {
        lv_snprintf(b, sizeof(b), "%s", in_ok ? switch_name(in->switches[i]) : "--");
        char lb[16];
        lv_snprintf(lb, sizeof(lb), "拨杆 %u", (unsigned)(i + 1u));
        diag_kv_set(kv, &n, max, lb, b);
    }
    diag_kv_set(kv, &n, max, "状态", st);
    return n;
}

static uint8_t diag_collect_rgb(diag_kv_t *kv, uint8_t max)
{
    uint8_t n = 0;
    static const char *bri[YJC_LED_BRI_COUNT] = {"低", "中", "高"};
    diag_kv_set(kv, &n, max, "测试色", s_diag_rgb_active ? k_diag_rgb_names[s_diag_rgb_idx] : "无");
    diag_kv_set(kv, &n, max, "亮度", bri[s_led_bri < YJC_LED_BRI_COUNT ? s_led_bri : YJC_LED_BRI_MID]);
    diag_kv_set(kv, &n, max, "状态", s_diag_rgb_active ? "测试中" : "未检测");
    return n;
}

static uint8_t diag_collect_mpu(diag_kv_t *kv, uint8_t max)
{
    uint8_t n = 0;
    char b[40];
    lv_snprintf(b, sizeof(b), "0x%02X", s_diag_mpu_who);
    diag_kv_set(kv, &n, max, "WHO_AM_I", b);
    static const char *an[3] = {"ACC X", "ACC Y", "ACC Z"};
    for (int i = 0; i < 3; i++) {
        int v = s_diag_mpu_accel[i] - (s_diag_mpu_off_valid ? s_diag_mpu_off[i] : 0);
        lv_snprintf(b, sizeof(b), "%d", v);
        diag_kv_set(kv, &n, max, an[i], b);
    }
    diag_kv_set(kv, &n, max, "零偏", s_diag_mpu_off_valid ? "已校准" : "未校准");
    diag_kv_set(kv, &n, max, "状态", s_diag_mpu_valid ? "正常" : "异常");
    return n;
}

static uint8_t diag_collect_battery(const yjc_power_snapshot_t *pw, diag_kv_t *kv, uint8_t max, bool pw_ok)
{
    uint8_t n = 0;
    char b[40];
    if (pw_ok) {
        lv_snprintf(b, sizeof(b), "%u mV", (unsigned)pw->mv);
    } else {
        lv_snprintf(b, sizeof(b), "--");
    }
    diag_kv_set(kv, &n, max, "电压", b);
    if (pw_ok) {
        lv_snprintf(b, sizeof(b), "%u%%", (unsigned)pw->level);
    } else {
        lv_snprintf(b, sizeof(b), "--");
    }
    diag_kv_set(kv, &n, max, "电量", b);
    fmt_scale(b, sizeof(b), yjc_power_bat_cal_get());
    diag_kv_set(kv, &n, max, "标定系数", b);
    diag_kv_set(kv, &n, max, "校准状态", yjc_power_bat_cal_is_saved() ? "已校准" : "默认系数");
    diag_kv_set(kv, &n, max, "状态", pw_ok ? (pw->critical ? "严重低电" : (pw->low ? "低电" : "正常")) : "异常");
    return n;
}

static uint8_t diag_collect_charge(const yjc_power_snapshot_t *pw, diag_kv_t *kv, uint8_t max, bool pw_ok)
{
    uint8_t n = 0;
    char b[40];
    diag_kv_set(kv, &n, max, "状态", pw_ok ? charge_name(pw->charge) : "异常");
    lv_snprintf(b, sizeof(b), "0x%02X", pw_ok ? pw->raw_status : 0u);
    diag_kv_set(kv, &n, max, "原始 P1", b);
    if (pw_ok) {
        diag_kv_set(kv, &n, max, "CHRG", pw->chrg_low ? "低" : "高");
        diag_kv_set(kv, &n, max, "IP LED", pw->ip_led_low ? "低" : "高");
        diag_kv_set(kv, &n, max, "PG", pw->pg_low ? "低" : "高");
    }
    diag_kv_set(kv, &n, max, "检测", pw_ok ? "正常" : "异常");
    return n;
}

static uint8_t diag_collect_nvs(diag_kv_t *kv, uint8_t max)
{
    uint8_t n = 0;
    diag_kv_set(kv, &n, max, "只读检查",
                !s_diag_nvs_read_valid ? "未检测" : (s_diag_nvs_read_err == ESP_OK ? "PASS" : "FAIL"));
    diag_kv_set(kv, &n, max, "读写测试", !s_diag_nvs_tested ? "未测试" : (s_diag_nvs_err == ESP_OK ? "PASS" : "FAIL"));
    diag_kv_set(kv, &n, max, "范围", "仅 selftest 命名空间");
    return n;
}

static uint8_t diag_collect_tca(diag_kv_t *kv, uint8_t max)
{
    uint8_t n = 0;
    diag_kv_set(kv, &n, max, "0x20 TCA1", s_diag_i2c_valid ? (s_diag_i2c.tca1_ack ? "ACK" : "NO ACK") : "未检测");
    diag_kv_set(kv, &n, max, "0x21 TCA2", s_diag_i2c_valid ? (s_diag_i2c.tca2_ack ? "ACK" : "NO ACK") : "未检测");
    diag_kv_set(kv, &n, max, "总线 I2C1", s_diag_i2c.i2c1_ok ? "正常" : "异常");
    return n;
}

static uint8_t diag_collect_ads(diag_kv_t *kv, uint8_t max)
{
    uint8_t n = 0;
    char b[40];
    uint16_t raw[YJC_AXIS_COUNT] = {0};
    yjc_input_get_raw_axes(raw);
    diag_kv_set(kv, &n, max, "0x48 ADS7828", s_diag_i2c_valid ? (s_diag_i2c.ads7828_ack ? "ACK" : "NO ACK") : "未检测");
    diag_kv_set(kv, &n, max, "总线 I2C0", s_diag_i2c.i2c0_ok ? "正常" : "异常");
    for (uint8_t i = 0; i < YJC_AXIS_COUNT; i++) {
        char lb[24];
        lv_snprintf(lb, sizeof(lb), "%s 原码", k_diag_axis_names[i]);
        lv_snprintf(b, sizeof(b), "%u", (unsigned)raw[i]);
        diag_kv_set(kv, &n, max, lb, b);
    }
    return n;
}

static uint8_t diag_collect_rf(diag_kv_t *kv, uint8_t max, const char *st)
{
    uint8_t n = 0;
    char b[40];
    yjc_link_status_t lk = {0};
    (void)yjc_link_status(&lk);
    lv_snprintf(b, sizeof(b), "0x%02X", s_diag_rf_status);
    diag_kv_set(kv, &n, max, "STATUS", b);
    lv_snprintf(b, sizeof(b), "0x%02X", s_diag_rf_config);
    diag_kv_set(kv, &n, max, "CONFIG", b);
    diag_kv_set(kv, &n, max, "SPI", s_diag_rf_err == ESP_OK ? "正常" : "异常");
    diag_kv_set(kv, &n, max, "链路", lk.up ? "在线" : "搜索");
    diag_kv_set(kv, &n, max, "检测", st);
    return n;
}

static uint8_t diag_collect_check(uint8_t dev, diag_kv_t *kv, uint8_t max)
{
    yjc_input_snapshot_t in = {0};
    yjc_power_snapshot_t pw = {0};
    bool in_ok = yjc_input_snapshot(&in);
    bool pw_ok = yjc_power_snapshot(&pw);
    const char *st = diag_status_str(diag_device_status(dev));

    switch (dev) {
    case DIAG_DEV_STICKS:
    case DIAG_DEV_KNOBS:
        return diag_collect_axes(dev, &in, kv, max, in_ok, st);
    case DIAG_DEV_SWITCHES:
        return diag_collect_switches(&in, kv, max, in_ok, st);
    case DIAG_DEV_RGB:
        return diag_collect_rgb(kv, max);
    case DIAG_DEV_MPU:
        return diag_collect_mpu(kv, max);
    case DIAG_DEV_BATTERY:
        return diag_collect_battery(&pw, kv, max, pw_ok);
    case DIAG_DEV_CHARGE:
        return diag_collect_charge(&pw, kv, max, pw_ok);
    case DIAG_DEV_NVS:
        return diag_collect_nvs(kv, max);
    case DIAG_DEV_TCA:
        return diag_collect_tca(kv, max);
    case DIAG_DEV_ADS:
        return diag_collect_ads(kv, max);
    case DIAG_DEV_RF:
        return diag_collect_rf(kv, max, st);
    default:
        return 0;
    }
}

static lv_obj_t *diag_list_row(lv_obj_t *parent, int y, const char *label, diag_status_t st, bool sel)
{
    lv_obj_t *row = ui_plain(parent, sel ? UI_COLOR_SEL : UI_COLOR_CARD, UI_RADIUS_ROW);
    lv_obj_set_size(row, 216, 24);
    lv_obj_set_pos(row, 12, y);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_border_color(row, ui_color(UI_COLOR_BORDER), 0);
    lv_obj_t *rl = ui_text(row, label, UI_COLOR_TEXT);
    lv_obj_align(rl, LV_ALIGN_LEFT_MID, 8, 0);
    lv_obj_t *vl = ui_text(row, diag_status_str(st), diag_status_color(st));
    lv_obj_align(vl, LV_ALIGN_RIGHT_MID, -22, 0);
    lv_obj_t *ar = ui_text(row, ">", UI_VALUE_ACTION);
    lv_obj_align(ar, LV_ALIGN_RIGHT_MID, -8, 0);
    return row;
}

static void diag_list_ensure_visible(uint8_t dev)
{
    if (s_diag_scroll == NULL || dev >= DIAG_DEV_COUNT || s_diag_rows[dev] == NULL) {
        return;
    }
    int32_t top = s_diag_row_y[dev];
    int32_t bottom = top + lv_obj_get_height(s_diag_rows[dev]);
    int32_t sy = lv_obj_get_scroll_y(s_diag_scroll);
    int32_t vh = lv_obj_get_height(s_diag_scroll);
    int32_t target = sy;
    if (top < sy) {
        target = top;
    } else if (bottom > sy + vh) {
        target = bottom - vh;
    }
    if (target != sy) {
        lv_obj_scroll_to_y(s_diag_scroll, target, LV_ANIM_OFF);
    }
}

static void diag_row_set_sel(lv_obj_t *row, bool sel)
{
    ui_row_set_selected(row, sel);
}

static void diag_list_set_sel(uint8_t old_dev, uint8_t new_dev)
{
    if (old_dev < DIAG_DEV_COUNT) {
        diag_row_set_sel(s_diag_rows[old_dev], false);
    }
    if (new_dev < DIAG_DEV_COUNT) {
        diag_row_set_sel(s_diag_rows[new_dev], true);
    }
    diag_list_ensure_visible(new_dev);
}

void diag_list_build(void)
{
    memset(s_diag_rows, 0, sizeof(s_diag_rows));
    memset(s_diag_row_y, 0, sizeof(s_diag_row_y));
    s_diag_scroll = lv_obj_create(s_level2);
    lv_obj_remove_style_all(s_diag_scroll);
    lv_obj_set_size(s_diag_scroll, 240, 276);
    lv_obj_set_pos(s_diag_scroll, 0, UI_NAVBAR_H);
    lv_obj_set_style_bg_opa(s_diag_scroll, LV_OPA_TRANSP, 0);
    lv_obj_set_style_pad_all(s_diag_scroll, 0, 0);
    lv_obj_set_scroll_dir(s_diag_scroll, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_diag_scroll, LV_SCROLLBAR_MODE_OFF);

    int y = 4;
    for (uint8_t g = 0; g < DIAG_GROUP_COUNT; g++) {
        lv_obj_t *gl = ui_text(s_diag_scroll, k_diag_group_names[g], UI_COLOR_TEXT2);
        lv_obj_set_pos(gl, 12, y);
        y += 18;
        for (uint8_t dev = 0; dev < DIAG_DEV_COUNT; dev++) {
            if (k_diag_devs[dev].group != g) {
                continue;
            }
            lv_obj_t *row =
                diag_list_row(s_diag_scroll, y, k_diag_devs[dev].label, diag_device_status(dev), dev == s_diag_sel);
            s_diag_rows[dev] = row;
            s_diag_row_y[dev] = (int16_t)y;
            y += 26;
        }
        y += 6;
    }
    lv_obj_update_layout(s_diag_scroll);
    diag_list_ensure_visible(s_diag_sel);
}

static void diag_detail_set_sel(uint8_t old_sel, uint8_t new_sel)
{
    if (old_sel < 2u) {
        diag_row_set_sel(s_diag_detail_rows[old_sel], false);
    }
    if (new_sel < 2u) {
        diag_row_set_sel(s_diag_detail_rows[new_sel], true);
    }
}

void diag_detail_build(void)
{
    char st[16];
    char cal[16];
    diag_status_t ds = diag_device_status(s_diag_item);
    lv_snprintf(st, sizeof(st), "%s", diag_status_str(ds));
    diag_cal_status(s_diag_item, cal, sizeof(cal));

    lv_obj_t *h1 = ui_text(s_level2, "设备状态", UI_COLOR_TEXT2);
    lv_obj_set_pos(h1, 12, 28);
    lv_obj_t *v1 = diag_value_label(s_level2, 46, "检测状态");
    lv_label_set_text(v1, st);
    lv_obj_set_style_text_color(v1, ui_color(diag_status_color(ds)), 0);
    lv_obj_t *v2 = diag_value_label(s_level2, 76, "校准状态");
    diag_set_value(v2, cal);

    lv_obj_t *h2 = ui_text(s_level2, "操作", UI_COLOR_TEXT2);
    lv_obj_set_pos(h2, 12, 110);
    s_diag_detail_rows[0] = ui_page_row_sized(s_level2, 128, "检测", ">", s_diag_detail_sel == 0u, 28);
    ui_row_set_value_color(s_diag_detail_rows[0], UI_VALUE_ACTION);
    s_diag_detail_rows[1] = NULL;
    if (k_diag_devs[s_diag_item].calibratable) {
        s_diag_detail_rows[1] = ui_page_row_sized(s_level2, 160, "校准", ">", s_diag_detail_sel == 1u, 28);
        ui_row_set_value_color(s_diag_detail_rows[1], UI_VALUE_ACTION);
    }
}

void diag_check_build(void)
{
    if (s_diag_item == DIAG_DEV_MOTOR) {
        diag_motor_test_build();
        return;
    }
    if (s_diag_item == DIAG_DEV_SPEAKER) {
        diag_speaker_test_build();
        return;
    }
    diag_test_rows_clear();
    diag_kv_t kv[8];
    s_diag_kv_n = diag_collect_check(s_diag_item, kv, 8);
    for (uint8_t i = 0; i < s_diag_kv_n; i++) {
        s_diag_val[i] = diag_value_label(s_level2, 30 + i * 29, kv[i].label);
        diag_set_value(s_diag_val[i], kv[i].value);
    }
}

static void diag_check_refresh(void)
{
    if (s_diag_state != DIAG_STATE_CHECK || s_diag_item == DIAG_DEV_MOTOR || s_diag_item == DIAG_DEV_SPEAKER) {
        return;
    }
    diag_kv_t kv[8];
    uint8_t n = diag_collect_check(s_diag_item, kv, 8);
    if (n > s_diag_kv_n) {
        n = s_diag_kv_n;
    }
    for (uint8_t i = 0; i < n; i++) {
        diag_set_value(s_diag_val[i], kv[i].value);
    }
}

static void diag_rgb_apply(void)
{
    uint32_t c = k_diag_rgb_colors[s_diag_rgb_idx < 5u ? s_diag_rgb_idx : 0u];
    yjc_led_set_test_rgb((uint8_t)((c >> 16) & 0xFFu), (uint8_t)((c >> 8) & 0xFFu), (uint8_t)(c & 0xFFu));
}

void diag_rebuild(void)
{
    settings_page_build();
}

static void diag_enter_check(void)
{
    uint32_t ms = (uint32_t)(esp_timer_get_time() / 1000);
    s_diag_last_ms = ms;
    s_diag_slow_ms = ms;
    if (s_diag_item == DIAG_DEV_KEYS) {
        s_diag_state = DIAG_STATE_KEYS;
        diag_rebuild();
        return;
    }
    if (s_diag_item == DIAG_DEV_DISPLAY) {
        diag_test_reset(DIAG_DEV_DISPLAY);
        s_diag_state = DIAG_STATE_DISPLAY;
        diag_rebuild();
        return;
    }
    if (s_diag_item == DIAG_DEV_RGB) {
        s_diag_rgb_active = true;
        s_diag_rgb_idx = 0;
        diag_rgb_apply();
    } else if (s_diag_item == DIAG_DEV_NVS) {
        s_diag_nvs_tested = false;
        s_diag_nvs_err = ESP_FAIL;
        s_diag_nvs_read_err = yjc_diag_nvs_read_check();
        s_diag_nvs_read_valid = true;
    } else if (s_diag_item == DIAG_DEV_MOTOR || s_diag_item == DIAG_DEV_SPEAKER) {
        diag_test_reset(s_diag_item);
    } else {
        diag_slow_refresh(s_diag_item);
    }
    s_diag_state = DIAG_STATE_CHECK;
    diag_rebuild();
}

static void diag_enter_cal(void)
{
    s_diag_state = calib_enter(s_diag_item);
    diag_rebuild();
}

static bool diag_list_key(uint8_t key_id)
{
    if (key_id == YJC_KEY_UP_ID || key_id == YJC_KEY_DOWN_ID) {
        uint8_t old_sel = s_diag_sel;
        s_diag_sel = (uint8_t)((s_diag_sel + (key_id == YJC_KEY_DOWN_ID ? 1u : DIAG_DEV_COUNT - 1u)) % DIAG_DEV_COUNT);
        diag_list_set_sel(old_sel, s_diag_sel);
    } else if (key_id == YJC_KEY_A_ID) {
        s_diag_item = s_diag_sel;
        s_diag_detail_sel = 0;
        s_diag_nvs_tested = false;
        s_diag_nvs_err = ESP_FAIL;
        diag_probe_all();
        s_diag_state = DIAG_STATE_DETAIL;
        diag_rebuild();
    } else if (key_id == YJC_KEY_B_ID) {
        settings_page_exit_diag();
    }
    return true;
}

static bool diag_detail_key(uint8_t key_id)
{
    if ((key_id == YJC_KEY_UP_ID || key_id == YJC_KEY_DOWN_ID) && k_diag_devs[s_diag_item].calibratable) {
        uint8_t old_sel = s_diag_detail_sel;
        s_diag_detail_sel = (uint8_t)(s_diag_detail_sel ^ 1u);
        diag_detail_set_sel(old_sel, s_diag_detail_sel);
    } else if (key_id == YJC_KEY_A_ID) {
        if (s_diag_detail_sel == 1u && k_diag_devs[s_diag_item].calibratable) {
            diag_enter_cal();
        } else {
            diag_enter_check();
        }
    } else if (key_id == YJC_KEY_B_ID) {
        s_diag_sel = s_diag_item;
        diag_probe_all();
        s_diag_state = DIAG_STATE_LIST;
        diag_rebuild();
    }
    return true;
}

static bool diag_check_key(uint8_t key_id)
{
    if (s_diag_item == DIAG_DEV_MOTOR || s_diag_item == DIAG_DEV_SPEAKER) {
        return diag_test_key(key_id, s_diag_item == DIAG_DEV_MOTOR);
    }
    if (key_id == YJC_KEY_B_ID) {
        if (s_diag_item == DIAG_DEV_RGB) {
            yjc_led_clear_test();
            s_diag_rgb_active = false;
        }
        s_diag_state = DIAG_STATE_DETAIL;
        s_diag_detail_sel = 0;
        diag_rebuild();
        return true;
    }
    if (key_id == YJC_KEY_A_ID) {
        if (s_diag_item == DIAG_DEV_RGB) {
            s_diag_rgb_idx = (uint8_t)((s_diag_rgb_idx + 1u) % 5u);
            diag_rgb_apply();
            diag_rebuild();
        } else if (s_diag_item == DIAG_DEV_NVS) {
            s_diag_nvs_err = yjc_diag_nvs_test(); /* 仅写 selftest 命名空间 */
            s_diag_nvs_tested = true;
            diag_rebuild();
        }
    }
    return true;
}

static bool diag_display_key(uint8_t key_id)
{
    if (key_id == YJC_KEY_A_ID) {
        diag_display_next();
        diag_rebuild();
    } else if (key_id == YJC_KEY_B_ID) {
        s_diag_state = DIAG_STATE_DETAIL;
        s_diag_detail_sel = 0;
        diag_rebuild();
    }
    return true;
}

static bool diag_key(uint8_t key_id)
{
    if (s_diag_state == DIAG_STATE_LIST) {
        return diag_list_key(key_id);
    }
    if (s_diag_state == DIAG_STATE_DETAIL) {
        return diag_detail_key(key_id);
    }
    if (s_diag_state == DIAG_STATE_CHECK) {
        return diag_check_key(key_id);
    }
    if (s_diag_state == DIAG_STATE_DISPLAY) {
        return diag_display_key(key_id);
    }
    if (s_diag_state == DIAG_STATE_AXIS_CAL || s_diag_state == DIAG_STATE_BAT_CAL ||
        s_diag_state == DIAG_STATE_MPU_CAL) {
        return calib_key(key_id, s_diag_state);
    }
    return true;
}

static void diag_check_tick(uint32_t ms)
{
    if (ms - s_diag_last_ms < 150u) {
        return;
    }
    s_diag_last_ms = ms;
    if (s_diag_item == DIAG_DEV_MPU && ms - s_diag_slow_ms >= 500u) {
        s_diag_slow_ms = ms;
        diag_mpu_refresh();
    } else if ((s_diag_item == DIAG_DEV_TCA || s_diag_item == DIAG_DEV_ADS || s_diag_item == DIAG_DEV_RF) &&
               ms - s_diag_slow_ms >= 1000u) {
        s_diag_slow_ms = ms;
        diag_slow_refresh(s_diag_item);
    }
    diag_check_refresh();
}

static void diag_tick(void)
{
    uint32_t ms = (uint32_t)(esp_timer_get_time() / 1000);
    if (s_diag_state == DIAG_STATE_CHECK) {
        diag_check_tick(ms);
    } else if (s_diag_state == DIAG_STATE_KEYS) {
        diag_keys_tick();
    } else if (s_diag_state == DIAG_STATE_AXIS_CAL) {
        calib_tick(ms);
    }
}

uint8_t diag_current_item(void)
{
    return s_diag_item;
}

void diag_back_to_detail(uint8_t detail_sel, bool probe)
{
    s_diag_state = DIAG_STATE_DETAIL;
    s_diag_detail_sel = detail_sel;
    if (probe) {
        diag_probe_all();
    }
}

void diag_page_enter(void)
{
    s_diag_state = DIAG_STATE_LIST;
    s_diag_sel = 0;
    s_diag_item = 0;
    s_diag_detail_sel = 0;
    s_diag_nvs_tested = false;
    s_diag_nvs_err = ESP_FAIL;
    diag_probe_all();
}

void diag_page_leave(void)
{
    if (s_diag_state == DIAG_STATE_AXIS_CAL) {
        calib_cancel();
    }
    yjc_led_clear_test();
    s_diag_rgb_active = false;
    s_diag_state = DIAG_STATE_LIST;
    s_diag_detail_sel = 0;
}

bool diag_modal_key(uint8_t key_id, int event_id)
{
    if (s_diag_state != DIAG_STATE_KEYS) {
        return false;
    }
    if (key_id == YJC_KEY_MENU_ID && event_id == YJC_KEY_LONG) {
        s_diag_state = DIAG_STATE_DETAIL;
        s_diag_detail_sel = 0;
        diag_rebuild();
    }
    return true;
}

void diag_page_build(void)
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
    s_diag_scroll = NULL;

    /* 显示屏全屏测试：不画导航栏，直接铺满内容区 */
    if (s_diag_state == DIAG_STATE_DISPLAY) {
        diag_display_build();
        return;
    }

    static char path_buf[96];
    const char *path = "/ 设备检测&校准";
    if (s_diag_state == DIAG_STATE_DETAIL) {
        lv_snprintf(path_buf, sizeof(path_buf), "/ 设备检测&校准 / %s", k_diag_devs[s_diag_item].label);
        path = path_buf;
    } else if (s_diag_state == DIAG_STATE_CHECK || s_diag_state == DIAG_STATE_KEYS) {
        lv_snprintf(path_buf, sizeof(path_buf), "/ 设备检测&校准 / %s / 检测", k_diag_devs[s_diag_item].label);
        path = path_buf;
    } else if (s_diag_state == DIAG_STATE_AXIS_CAL || s_diag_state == DIAG_STATE_BAT_CAL ||
               s_diag_state == DIAG_STATE_MPU_CAL) {
        lv_snprintf(path_buf, sizeof(path_buf), "/ 设备检测&校准 / %s / 校准", k_diag_devs[s_diag_item].label);
        path = path_buf;
    }
    ui_navbar(s_level2, path);

    if (s_diag_state == DIAG_STATE_LIST) {
        diag_list_build();
    } else if (s_diag_state == DIAG_STATE_DETAIL) {
        diag_detail_build();
    } else if (s_diag_state == DIAG_STATE_CHECK) {
        diag_check_build();
    } else if (s_diag_state == DIAG_STATE_KEYS) {
        diag_keys_build();
    } else if (s_diag_state == DIAG_STATE_AXIS_CAL) {
        diag_axis_cal_build();
    } else if (s_diag_state == DIAG_STATE_BAT_CAL) {
        diag_bat_cal_build();
    } else if (s_diag_state == DIAG_STATE_MPU_CAL) {
        diag_mpu_cal_build();
    }
}

const char *diag_hint(void)
{
    if (s_diag_state == DIAG_STATE_LIST || s_diag_state == DIAG_STATE_DETAIL) {
        return "↑↓ 选择  A 进入  B 返回";
    }
    if (s_diag_state == DIAG_STATE_CHECK) {
        if (s_diag_item == DIAG_DEV_RGB) {
            return "A 切换颜色  B 返回";
        }
        if (s_diag_item == DIAG_DEV_SPEAKER || s_diag_item == DIAG_DEV_MOTOR) {
            return "↑↓ 选择 ←→ 调整 A 测试 B 返回";
        }
        if (s_diag_item == DIAG_DEV_NVS) {
            return "A 读写测试  B 返回";
        }
        return "实时监测  B 返回";
    }
    if (s_diag_state == DIAG_STATE_KEYS) {
        return "按键测试 长按 Menu 退出";
    }
    if (s_diag_state == DIAG_STATE_DISPLAY) {
        return "A 下一色  B 返回";
    }
    if (s_diag_state == DIAG_STATE_AXIS_CAL || s_diag_state == DIAG_STATE_BAT_CAL ||
        s_diag_state == DIAG_STATE_MPU_CAL) {
        return calib_hint(s_diag_state, s_diag_item);
    }
    return "B 返回";
}

bool diag_page_key(uint8_t key_id)
{
    return diag_key(key_id);
}

void diag_page_tick(void)
{
    diag_tick();
}
