#include "svc_model.h"

#include <stdio.h>
#include <string.h>

#include "esp_check.h"
#include "esp_log.h"
#include "nvs.h"
#include "svc_input.h"
#include "svc_storage.h"
#include "yjc_events.h"

ESP_EVENT_DEFINE_BASE(YJC_EVENT_MODEL);

static const char *TAG = "svc_model";

#define MODEL_NVS_KEY    "list"
#define MODEL_BLOB_MAGIC 0x594D4F44u /* "YMOD" */
#define MODEL_BLOB_VER   3u          /* 3: 模型增加绑定信息；v2 记录迁移保留实例 */

typedef struct {
    uint32_t magic;
    uint16_t ver;
    uint8_t count;
    uint8_t cur;
    yjc_model_t list[YJC_MODEL_MAX];
} model_blob_t;

/* v2 旧布局：无绑定字段，仅用于升级迁移 */
typedef struct {
    uint8_t tpl;
    char name[YJC_MODEL_NAME_MAX];
    uint8_t source[YJC_MODEL_CHANNELS];
    int8_t invert[YJC_MODEL_CHANNELS];
    int16_t trim[YJC_MODEL_CHANNELS];
    uint16_t min_us[YJC_MODEL_CHANNELS];
    uint16_t max_us[YJC_MODEL_CHANNELS];
    uint16_t expo[YJC_MODEL_CHANNELS];
    uint16_t failsafe_us[YJC_MODEL_CHANNELS];
} yjc_model_v2_t;

typedef struct {
    uint32_t magic;
    uint16_t ver;
    uint8_t count;
    uint8_t cur;
    yjc_model_v2_t list[YJC_MODEL_MAX];
} model_blob_v2_t;

static model_blob_t s_db = {.magic = MODEL_BLOB_MAGIC, .ver = MODEL_BLOB_VER};

/* NVS blob 读取/迁移缓冲：单份模型表约 1.4KB，放 main 任务栈会溢出（栈 3584B）。
 * v3 与 v2 迁移互斥使用，共用一块静态缓冲。 */
static union {
    model_blob_t v3;
    model_blob_v2_t v2;
} s_blob_read;

static const char *k_tpl_names[YJC_TPL_COUNT] = {
    "固定翼", "多旋翼", "轮式车", "履带差速", "船艇", "潜艇", "工程车",
};

const char *yjc_model_template_name(uint8_t tpl)
{
    return (tpl < YJC_TPL_COUNT) ? k_tpl_names[tpl] : "未知";
}

uint8_t yjc_model_template_channel_count(uint8_t tpl)
{
    /* 模板声明的通道数（协议帧仍固定 12ch；多旋翼按 12ch 保留扩展位） */
    static const uint8_t k_tpl_ch[YJC_TPL_COUNT] = {7, 12, 6, 6, 6, 4, 8};
    return (tpl < YJC_TPL_COUNT) ? k_tpl_ch[tpl] : YJC_MODEL_CHANNELS;
}

static void set_center_defaults(yjc_model_t *m)
{
    for (uint8_t ch = 0; ch < YJC_MODEL_CHANNELS; ch++) {
        m->source[ch] = 10; /* 固定中位 */
        m->invert[ch] = 0;
        m->trim[ch] = 0;
        m->min_us[ch] = 1000;
        m->max_us[ch] = 2000;
        m->expo[ch] = 0;
        m->failsafe_us[ch] = 1500;
    }
}

static void map_axis(yjc_model_t *m, uint8_t ch, uint8_t axis)
{
    m->source[ch] = axis;
}

static void map_switch(yjc_model_t *m, uint8_t ch, uint8_t sw)
{
    m->source[ch] = (uint8_t)(YJC_AXIS_COUNT + sw);
}

static void template_defaults(uint8_t tpl, yjc_model_t *m)
{
    memset(m, 0, sizeof(*m));
    m->tpl = tpl;
    set_center_defaults(m);
    switch (tpl) {
    case YJC_TPL_FIXEDWING:
        /* 注意：油门暂映射自回中摇杆 LY（松杆≈1500µs）。后续换「可切换回中/不回中」摇杆硬件后改非回中。 */
        map_axis(m, 0, YJC_AXIS_LY);
        map_axis(m, 1, YJC_AXIS_RX);
        map_axis(m, 2, YJC_AXIS_RY);
        map_axis(m, 3, YJC_AXIS_LX);
        map_axis(m, 4, YJC_AXIS_KNOB_L);
        map_axis(m, 5, YJC_AXIS_KNOB_R);
        map_switch(m, 6, 0);
        m->expo[1] = 300;
        m->expo[2] = 300;
        m->expo[3] = 200;
        m->failsafe_us[0] = 1000;
        break;
    case YJC_TPL_MULTIROTOR:
        /* 油门保持回中（中位≈悬停）；可用按键锁定当前油门值（功能后续实现）。 */
        map_axis(m, 0, YJC_AXIS_LY);
        map_axis(m, 1, YJC_AXIS_LX);
        map_axis(m, 2, YJC_AXIS_RY);
        map_axis(m, 3, YJC_AXIS_RX);
        map_axis(m, 4, YJC_AXIS_KNOB_L);
        map_axis(m, 5, YJC_AXIS_KNOB_R);
        map_switch(m, 6, 0);
        map_switch(m, 7, 1);
        m->failsafe_us[0] = 1000;
        break;
    case YJC_TPL_WHEELED:
    case YJC_TPL_BOAT:
        map_axis(m, 0, YJC_AXIS_LY);
        map_axis(m, 1, YJC_AXIS_RX);
        map_axis(m, 4, YJC_AXIS_KNOB_L);
        map_axis(m, 5, YJC_AXIS_KNOB_R);
        m->expo[1] = 100;
        break;
    case YJC_TPL_TRACKED:
        map_axis(m, 0, YJC_AXIS_LY);
        map_axis(m, 1, YJC_AXIS_RY);
        map_axis(m, 4, YJC_AXIS_KNOB_L);
        map_axis(m, 5, YJC_AXIS_KNOB_R);
        break;
    case YJC_TPL_SUBMARINE:
        /* 注意：油门暂映射自回中摇杆 LY，同固定翼，后续换可切换摇杆硬件。 */
        map_axis(m, 0, YJC_AXIS_LY);
        map_axis(m, 1, YJC_AXIS_RX);
        map_axis(m, 2, YJC_AXIS_KNOB_L);
        map_axis(m, 3, YJC_AXIS_KNOB_R);
        break;
    case YJC_TPL_ENGINEERING:
        map_axis(m, 0, YJC_AXIS_LY);
        map_axis(m, 1, YJC_AXIS_RX);
        map_axis(m, 2, YJC_AXIS_KNOB_L);
        map_axis(m, 3, YJC_AXIS_KNOB_R);
        map_axis(m, 4, YJC_AXIS_RY);
        map_axis(m, 5, YJC_AXIS_LX);
        map_switch(m, 6, 0);
        map_switch(m, 7, 1);
        break;
    default:
        break;
    }
}

static bool name_in_use(const char *name)
{
    for (uint8_t i = 0; i < s_db.count; i++) {
        if (strcmp(s_db.list[i].name, name) == 0) {
            return true;
        }
    }
    return false;
}

/* 按模板各自编号（01 起），取当前表内未使用的最小编号，避免删改后撞号。 */
static void default_name(uint8_t tpl, char *out, size_t len)
{
    const char *t = yjc_model_template_name(tpl);
    for (unsigned n = 1u; n <= 99u; n++) {
        snprintf(out, len, "%s %02u", t, n);
        if (!name_in_use(out)) {
            return;
        }
    }
    snprintf(out, len, "%s %02u", t, (unsigned)((s_db.count % 99u) + 1u));
}

static esp_err_t db_store(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(YJC_NVS_MODEL, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_blob(h, MODEL_NVS_KEY, &s_db, sizeof(s_db));
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

static bool blob_header_valid(uint32_t magic, uint16_t ver, uint8_t count, uint8_t cur, uint16_t expected_ver)
{
    return magic == MODEL_BLOB_MAGIC && ver == expected_ver && count >= 1u && count <= YJC_MODEL_MAX && cur < count;
}

static esp_err_t db_load(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(YJC_NVS_MODEL, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    size_t len = sizeof(s_blob_read.v3);
    err = nvs_get_blob(h, MODEL_NVS_KEY, &s_blob_read.v3, &len);
    if (err == ESP_OK && len == sizeof(s_blob_read.v3) &&
        blob_header_valid(s_blob_read.v3.magic, s_blob_read.v3.ver, s_blob_read.v3.count, s_blob_read.v3.cur,
                          MODEL_BLOB_VER)) {
        nvs_close(h);
        s_db = s_blob_read.v3;
        return ESP_OK;
    }

    /* v2 -> v3 迁移：保留模型实例，绑定信息初始为未绑定 */
    model_blob_v2_t *old = &s_blob_read.v2;
    size_t old_len = sizeof(*old);
    err = nvs_get_blob(h, MODEL_NVS_KEY, old, &old_len);
    nvs_close(h);
    if (err == ESP_OK && old_len == sizeof(*old) && blob_header_valid(old->magic, old->ver, old->count, old->cur, 2u)) {
        memset(&s_db, 0, sizeof(s_db));
        s_db.magic = MODEL_BLOB_MAGIC;
        s_db.ver = MODEL_BLOB_VER;
        s_db.count = old->count;
        s_db.cur = old->cur;
        for (uint8_t i = 0; i < old->count; i++) {
            yjc_model_t *dst = &s_db.list[i];
            const yjc_model_v2_t *src = &old->list[i];
            dst->tpl = src->tpl;
            memcpy(dst->name, src->name, sizeof(dst->name));
            memcpy(dst->source, src->source, sizeof(dst->source));
            memcpy(dst->invert, src->invert, sizeof(dst->invert));
            memcpy(dst->trim, src->trim, sizeof(dst->trim));
            memcpy(dst->min_us, src->min_us, sizeof(dst->min_us));
            memcpy(dst->max_us, src->max_us, sizeof(dst->max_us));
            memcpy(dst->expo, src->expo, sizeof(dst->expo));
            memcpy(dst->failsafe_us, src->failsafe_us, sizeof(dst->failsafe_us));
        }
        (void)db_store();
        ESP_LOGI(TAG, "model blob migrated v2 -> v3");
        return ESP_OK;
    }
    return ESP_ERR_NOT_FOUND;
}

esp_err_t yjc_model_init(void)
{
    if (db_load() == ESP_OK) {
        ESP_LOGI(TAG, "models loaded: %u, current=%u", s_db.count, s_db.cur);
        return ESP_OK;
    }
    memset(&s_db, 0, sizeof(s_db));
    s_db.magic = MODEL_BLOB_MAGIC;
    s_db.ver = MODEL_BLOB_VER;
    s_db.count = 0;
    s_db.cur = 0;
    template_defaults(YJC_TPL_MULTIROTOR, &s_db.list[0]);
    default_name(YJC_TPL_MULTIROTOR, s_db.list[0].name, sizeof(s_db.list[0].name));
    s_db.count = 1;
    (void)db_store();
    ESP_LOGI(TAG, "default model created");
    return ESP_OK;
}

uint8_t yjc_model_count(void)
{
    return s_db.count;
}

const yjc_model_t *yjc_model_at(uint8_t idx)
{
    return (idx < s_db.count) ? &s_db.list[idx] : NULL;
}

yjc_model_t *yjc_model_edit(uint8_t idx)
{
    return (idx < s_db.count) ? &s_db.list[idx] : NULL;
}

uint8_t yjc_model_current_index(void)
{
    return s_db.cur;
}

const yjc_model_t *yjc_model_current(void)
{
    return &s_db.list[s_db.cur];
}

esp_err_t yjc_model_select(uint8_t idx)
{
    if (idx >= s_db.count) {
        return ESP_ERR_INVALID_ARG;
    }
    s_db.cur = idx;
    esp_err_t err = db_store();
    if (err == ESP_OK) {
        (void)esp_event_post(YJC_EVENT_MODEL, YJC_MODEL_CHANGED, NULL, 0, 0);
    }
    return err;
}

esp_err_t yjc_model_create(uint8_t tpl, const char *name, uint8_t *out_idx)
{
    if (tpl >= YJC_TPL_COUNT || s_db.count >= YJC_MODEL_MAX) {
        return ESP_ERR_INVALID_ARG;
    }
    uint8_t idx = s_db.count;
    template_defaults(tpl, &s_db.list[idx]);
    if (name != NULL && name[0] != '\0') {
        strncpy(s_db.list[idx].name, name, YJC_MODEL_NAME_MAX - 1u);
    } else {
        default_name(tpl, s_db.list[idx].name, sizeof(s_db.list[idx].name));
    }
    s_db.count++;
    esp_err_t err = db_store();
    if (err != ESP_OK) {
        s_db.count--;
        return err;
    }
    if (out_idx != NULL) {
        *out_idx = idx;
    }
    return ESP_OK;
}

esp_err_t yjc_model_delete(uint8_t idx)
{
    if (s_db.count <= 1u || idx >= s_db.count) {
        return ESP_ERR_INVALID_ARG;
    }
    for (uint8_t i = idx; i + 1u < s_db.count; i++) {
        s_db.list[i] = s_db.list[i + 1u];
    }
    s_db.count--;
    if (s_db.cur >= s_db.count) {
        s_db.cur = (uint8_t)(s_db.count - 1u);
    }
    return db_store();
}

static int32_t clamp1000(int32_t v)
{
    if (v > 1000) {
        return 1000;
    }
    if (v < -1000) {
        return -1000;
    }
    return v;
}

static int32_t apply_expo(int32_t v, uint16_t expo)
{
    if (expo == 0u || v == 0) {
        return v;
    }
    int32_t a = (v < 0) ? -v : v;
    int32_t a3 = a * a / 1000 * a / 1000;
    int32_t out = a * (1000 - (int32_t)expo) / 1000 + a3 * (int32_t)expo / 1000;
    return (v < 0) ? -out : out;
}

bool yjc_model_apply_channels(uint16_t us_out[YJC_MODEL_CHANNELS])
{
    yjc_input_snapshot_t in;
    if (!yjc_input_snapshot(&in)) {
        return false;
    }
    const yjc_model_t *m = &s_db.list[s_db.cur];
    for (uint8_t ch = 0; ch < YJC_MODEL_CHANNELS; ch++) {
        uint8_t src = m->source[ch];
        int32_t v;
        if (src < YJC_AXIS_COUNT) {
            v = in.axes[src];
            if (src >= YJC_AXIS_KNOB_L) {
                /* 旋钮单极 0..1000 → 双极 -1000..+1000，使通道覆盖 1000..2000µs 满行程 */
                v = (v - 500) * 2;
            }
        } else if (src < YJC_AXIS_COUNT + YJC_SWITCH_COUNT) {
            v = (int32_t)in.switches[src - YJC_AXIS_COUNT] * 1000;
        } else {
            v = 0;
        }
        if (m->invert[ch]) {
            v = -v;
        }
        v += (int32_t)m->trim[ch] * 10;
        v = clamp1000(v);
        v = apply_expo(v, m->expo[ch]);
        v = clamp1000(v);

        int32_t us;
        if (v >= 0) {
            us = 1500 + v * ((int32_t)m->max_us[ch] - 1500) / 1000;
        } else {
            us = 1500 + v * (1500 - (int32_t)m->min_us[ch]) / 1000;
        }
        if (us < 1000) {
            us = 1000;
        }
        if (us > 2000) {
            us = 2000;
        }
        us_out[ch] = (uint16_t)us;
    }
    return true;
}

esp_err_t yjc_model_save(void)
{
    return db_store();
}

bool yjc_model_binding_get(uint8_t idx, yjc_model_binding_t *out)
{
    if (out != NULL) {
        memset(out, 0, sizeof(*out));
    }
    if (idx >= s_db.count) {
        return false;
    }
    const yjc_model_t *m = &s_db.list[idx];
    if (out != NULL && m->bound) {
        out->bound = true;
        memcpy(out->addr, m->bind_addr, sizeof(out->addr));
        out->seed = m->bind_seed;
    }
    return m->bound != 0;
}

esp_err_t yjc_model_binding_set(uint8_t idx, const uint8_t addr[YJ_LINK_ADDR_LEN], uint32_t seed)
{
    if (idx >= s_db.count || addr == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    yjc_model_t backup = s_db.list[idx];
    s_db.list[idx].bound = 1u;
    memcpy(s_db.list[idx].bind_addr, addr, sizeof(s_db.list[idx].bind_addr));
    s_db.list[idx].bind_seed = seed;
    esp_err_t err = db_store();
    if (err != ESP_OK) {
        s_db.list[idx] = backup;
    }
    return err;
}

esp_err_t yjc_model_binding_clear(uint8_t idx)
{
    if (idx >= s_db.count) {
        return ESP_ERR_INVALID_ARG;
    }
    yjc_model_t backup = s_db.list[idx];
    s_db.list[idx].bound = 0u;
    memset(s_db.list[idx].bind_addr, 0, sizeof(s_db.list[idx].bind_addr));
    s_db.list[idx].bind_seed = 0u;
    esp_err_t err = db_store();
    if (err != ESP_OK) {
        s_db.list[idx] = backup;
    }
    return err;
}
