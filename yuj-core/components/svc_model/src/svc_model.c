#include "svc_model.h"

#include <string.h>

#include "svc_input.h"
#include "yjc_events.h"

ESP_EVENT_DEFINE_BASE(YJC_EVENT_MODEL);

static yjc_model_snapshot_t s_model;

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

esp_err_t yjc_model_init(void)
{
    memset(&s_model, 0, sizeof(s_model));
    strncpy(s_model.name, "默认模型", YJC_MODEL_NAME_MAX - 1u);
    for (uint8_t ch = 0; ch < YJC_MODEL_CHANNELS; ch++) {
        s_model.source[ch] = ch; /* 0–5 轴、6–9 拨杆、10–11 固定中位 */
        s_model.invert[ch] = 0;
        s_model.trim[ch] = 0;
        s_model.min_us[ch] = 1000;
        s_model.max_us[ch] = 2000;
        s_model.expo[ch] = 0;
        s_model.failsafe_us[ch] = (ch == 0u) ? 1000u : 1500u;
    }
    return ESP_OK;
}

const yjc_model_snapshot_t *yjc_model_current(void)
{
    return &s_model;
}

static int32_t channel_raw(const yjc_input_snapshot_t *in, uint8_t ch)
{
    uint8_t src = s_model.source[ch];
    int32_t v;
    if (src < YJC_AXIS_COUNT) {
        v = in->axes[src];
    } else if (src < YJC_AXIS_COUNT + YJC_SWITCH_COUNT) {
        v = (int32_t)in->switches[src - YJC_AXIS_COUNT] * 1000;
    } else {
        v = 0;
    }
    return v;
}

static int32_t apply_expo(int32_t v, uint16_t expo)
{
    if (expo == 0u || v == 0) {
        return v;
    }
    int32_t a = (v < 0) ? -v : v;
    /* 三次 EXPO：out = a*(1-e) + a^3*e（归一化千分比），结果范围 0..1000 */
    int32_t a3 = a * a / 1000 * a / 1000; /* a^3 / 1e6 */
    int32_t out = a * (1000 - (int32_t)expo) / 1000 + a3 * (int32_t)expo / 1000;
    return (v < 0) ? -out : out;
}

bool yjc_model_apply_channels(uint16_t us_out[YJC_MODEL_CHANNELS])
{
    yjc_input_snapshot_t in;
    if (!yjc_input_snapshot(&in)) {
        return false;
    }
    for (uint8_t ch = 0; ch < YJC_MODEL_CHANNELS; ch++) {
        int32_t v = channel_raw(&in, ch);
        if (s_model.invert[ch]) {
            v = -v;
        }
        v += (int32_t)s_model.trim[ch] * 10;
        v = clamp1000(v);
        v = apply_expo(v, s_model.expo[ch]);
        v = clamp1000(v);

        int32_t us;
        if (v >= 0) {
            us = 1500 + v * ((int32_t)s_model.max_us[ch] - 1500) / 1000;
        } else {
            us = 1500 + v * (1500 - (int32_t)s_model.min_us[ch]) / 1000;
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
