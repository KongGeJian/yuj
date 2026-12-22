#include "svc_input.h"

#include <stdatomic.h>
#include <string.h>

#include "esp_event.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal_input.h"
#include "hal_io.h"
#include "yjc_events.h"
#include "nvs.h"
#include "svc_storage.h"

ESP_EVENT_DEFINE_BASE(YJC_EVENT_INPUT);

/* ---- 服务常量 ---- */
#define INPUT_TASK_NAME  "svc_input"
#define INPUT_TASK_PRIO  20
#define INPUT_TASK_STACK 4096
/* 与 link_task 分核：ADS7828 8ch 实测 ~2.2ms（非 0.8ms），与 link(21) 同核会被抢占致
 * I2C 事务超时/FAULT 且 2.65+2.2ms 超出 4ms 预算；core 0 上 input(20) 高于 UI(5)/电源(4)/反馈(3)。 */
#define INPUT_TASK_CORE        0
#define INPUT_PERIOD_MS        4
#define INPUT_DEBOUNCE_SAMPLES 2 /* 轮询组：连续 2 拍一致才生效（8ms） */
#define INPUT_DIRECT_SAMPLES   3 /* 直连键：再叠加 1 次确认（12ms） */
#define INPUT_LONG_PRESS_MS    600
#define INPUT_FAULT_SAMPLES    5 /* I2C 连续失败 ≥5 拍(20ms) → unhealthy，过滤瞬态抖动 */

/* ---- 轴：raw 12bit → ±1000（零点采集 + 行程分段映射） ---- */
#define AXIS_LIMIT             1000
#define AXIS_RAW_MAX           4095
#define AXIS_SELF_CENTER_COUNT 4  /* CH0–3 摇杆回中轴；CH4–5 为绝对旋钮（不做零点采集/跟踪） */
#define AXIS_ZERO_TRACK_BAND   32 /* 近中位 ±32 码内才慢跟踪（每拍 ±1），带外不跟，避免吃掉杆量 */
#define AXIS_FILTER_SHIFT      2  /* 一阶低通 α=1/4（4ms 节拍 → τ≈16ms），压 ADC 末位抖动 */
#define AXIS_ZERO_CAPTURE_MS   2000u

/*
 * 物理接线映射（2026-12-19 首板实测，2026-12-20 统一极性，见 system-design.md §2.1）。
 * 摇杆 6P 线序与原理图网络名交叉：ADS7828 CH0（网名 LX）=左摇杆纵向、CH1（网名 LY）=左摇杆横向、
 * CH2（网名 RX）=右摇杆纵向、CH3（网名 RY）=右摇杆横向、CH4=左旋钮 KNOB_L、CH5=右旋钮 KNOB_R。
 * 统一输出语义：摇杆 X 右为正（左负右正 ±1000）、Y 上为正（上正下负 ±1000）；
 * 旋钮为单极绝对轴：左端/最小 = 0，右端/最大 = 1000（A 页显示 0–100）。
 */
typedef struct {
    uint8_t ch;
    int8_t sign;
} axis_map_t;

static const axis_map_t s_axis_map[YJC_AXIS_COUNT] = {
    [YJC_AXIS_LX] = {.ch = 1, .sign = 1},      /* 左摇杆横向：左负右正 */
    [YJC_AXIS_LY] = {.ch = 0, .sign = -1},     /* 左摇杆纵向：上正下负 */
    [YJC_AXIS_RX] = {.ch = 3, .sign = -1},     /* 右摇杆横向：左负右正（硬件左正 → 取反） */
    [YJC_AXIS_RY] = {.ch = 2, .sign = 1},      /* 右摇杆纵向：上正下负 */
    [YJC_AXIS_KNOB_L] = {.ch = 4, .sign = -1}, /* 左旋钮：硬件左正右负 → 取反后左 0 / 右 1000 */
    [YJC_AXIS_KNOB_R] = {.ch = 5, .sign = -1}, /* 右旋钮：同左旋钮 */
};

typedef struct {
    int16_t zero;
    int16_t min_raw;
    int16_t max_raw;
} axis_cal_t;

/* 校准表：采样任务写 zero、UI 任务写端点/读取，统一用 s_cal_mux 保护 */
static axis_cal_t s_cal[YJC_AXIS_COUNT] = {
    {2048, 0, AXIS_RAW_MAX}, {2048, 0, AXIS_RAW_MAX}, {2048, 0, AXIS_RAW_MAX},
    {2048, 0, AXIS_RAW_MAX}, {2048, 0, AXIS_RAW_MAX}, {2048, 0, AXIS_RAW_MAX},
};
static portMUX_TYPE s_cal_mux = portMUX_INITIALIZER_UNLOCKED;

/*
 * 零点采集控制：UI 只投递请求（原子），采样任务独占累计与收敛。
 * 上电自动采集两次 init 不可重复触发，故请求只在首次 init 投递。
 */
static atomic_bool s_zero_req;
static atomic_bool s_zero_cancel;
static atomic_bool s_cal_saved;
static atomic_uint s_zero_req_ms;
static atomic_bool s_zero_done;
static bool s_zero_active; /* 仅采样任务写 */
static int64_t s_zero_start_us;
static int64_t s_zero_acc[YJC_AXIS_COUNT];
static uint32_t s_zero_n;
static int8_t s_range_axis = -1; /* 行程采集轴；-1 = 未采集 */
static int16_t s_range_min;
static int16_t s_range_max;
/* 端点采样控制：UI 只投递请求/取均值，采样任务独占累计 */
static atomic_bool s_point_req;
static atomic_bool s_point_cancel;
static atomic_bool s_point_done;
static atomic_uint s_point_req_axis;
static atomic_uint s_point_req_ms;
static bool s_point_active; /* 仅采样任务写 */
static uint8_t s_point_axis;
static int64_t s_point_start_us;
static uint32_t s_point_duration_ms;
static int32_t s_point_acc;
static uint32_t s_point_n;
static int16_t s_point_avg;
static uint8_t s_point_result_axis;
static bool s_point_valid;

/* ---- 去抖器 ---- */
typedef struct {
    bool stable;
    uint8_t same;
} deb_bool_t;

typedef struct {
    int8_t stable;
    uint8_t same;
} deb_i8_t;

static bool deb_bool_update(deb_bool_t *d, bool raw, uint8_t need)
{
    if (raw == d->stable) {
        d->same = 0;
        return d->stable;
    }
    if (++d->same >= need) {
        d->stable = raw;
        d->same = 0;
    }
    return d->stable;
}

static int8_t deb_i8_update(deb_i8_t *d, int8_t raw, uint8_t need)
{
    if (raw == d->stable) {
        d->same = 0;
        return d->stable;
    }
    if (++d->same >= need) {
        d->stable = raw;
        d->same = 0;
    }
    return d->stable;
}

/* ---- 运行态（仅采样任务写） ---- */
typedef struct {
    deb_bool_t deb;
    bool down;
    bool long_fired;
    int64_t press_us;
    uint32_t held_ms;
} key_run_t;

static key_run_t s_keys[YJC_KEY_COUNT];
static deb_i8_t s_sw_deb[YJC_SWITCH_COUNT];
static int8_t s_switches[YJC_SWITCH_COUNT];
static int16_t s_axes[YJC_AXIS_COUNT];

static uint16_t s_raw[INPUT_ADC_CHANNELS];     /* 最近一次成功读到的芯片通道原始码值（按 CH0..7 索引） */
static uint16_t s_axis_raw[YJC_AXIS_COUNT];    /* 按轴映射重排后的原始码值（按 YJC_AXIS_* 索引） */
static int32_t s_axis_filt_q8[YJC_AXIS_COUNT]; /* 轴原始码值一阶低通（Q8 定点，输入/输出均为 raw） */
static bool s_axis_filt_valid;
static uint16_t s_tca1_ports = 0xFFFF; /* 上电全高：无键按下、拨杆中位 */
static uint16_t s_tca2_ports = 0xFFFF;
static uint8_t s_direct_bits;
static uint32_t s_fail_count;
static uint32_t s_seq;

/* ---- 快照双缓冲 ---- */
static yjc_input_snapshot_t s_buf[2];
static atomic_uint s_snap_idx;
static atomic_bool s_started;
static atomic_bool s_healthy = true;
static bool s_inited;
static TaskHandle_t s_task;

/* ---- 事件发布 ---- */
static void post_key_event(uint8_t key_id, int32_t event_id, uint32_t held_ms)
{
    yjc_key_event_t evt = {.key_id = key_id, .held_ms = held_ms};
    /* 实时任务：不等待；默认事件循环不存在时静默丢弃 */
    (void)esp_event_post(YJC_EVENT_INPUT, event_id, &evt, sizeof(evt), 0);
}

static void post_input_fault(void)
{
    (void)esp_event_post(YJC_EVENT_INPUT, YJC_INPUT_FAULT, NULL, 0, 0);
}

/* ---- 按键：去抖后做边沿语义 ---- */
static void apply_key(uint8_t id, bool raw_pressed, int64_t now_us)
{
    key_run_t *k = &s_keys[id];
    uint8_t need = (id == YJC_KEY_VIEW_ID || id == YJC_KEY_MENU_ID) ? INPUT_DIRECT_SAMPLES : INPUT_DEBOUNCE_SAMPLES;
    bool pressed = deb_bool_update(&k->deb, raw_pressed, need);

    if (pressed && !k->down) {
        k->down = true;
        k->long_fired = false;
        k->held_ms = 0;
        k->press_us = now_us;
        post_key_event(id, YJC_KEY_DOWN, 0);
    } else if (pressed && k->down) {
        k->held_ms = (uint32_t)((now_us - k->press_us) / 1000);
        if (!k->long_fired && k->held_ms >= INPUT_LONG_PRESS_MS) {
            k->long_fired = true;
            post_key_event(id, YJC_KEY_LONG, k->held_ms);
        }
    } else if (!pressed && k->down) {
        k->held_ms = (uint32_t)((now_us - k->press_us) / 1000);
        k->down = false;
        post_key_event(id, YJC_KEY_UP, k->held_ms);
    }
}

/*
 * 拨杆解码表：TCA2 P0，4杆×2输入(P0_0..P0_7)，2-3-3-2布局，3档编码
 * 低有效：1/0=上(+1)，1/1=中(0)，0/1=下(-1)，0/0=异常按0
 * 2档杆未接输入恒无效，只出0与单侧。换杆/改档位只改此表
 */
typedef struct {
    uint8_t bit_a;
    uint8_t bit_b;
    uint8_t active_level; /* 选中侧的有效电平，本板为低有效（原理图/实物已确认） */
} lever_map_t;

static const lever_map_t s_lever_map[YJC_SWITCH_COUNT] = {
    {.bit_a = 0, .bit_b = 1, .active_level = 0}, /* LEV1 = P0_0/1 */
    {.bit_a = 2, .bit_b = 3, .active_level = 0}, /* LEV2 = P0_2/3 */
    {.bit_a = 4, .bit_b = 5, .active_level = 0}, /* LEV3 = P0_4/5 */
    {.bit_a = 6, .bit_b = 7, .active_level = 0}, /* LEV4 = P0_6/7 */
};

static int8_t decode_switch(uint16_t tca2_p0, uint8_t idx)
{
    const lever_map_t *m = &s_lever_map[idx];
    bool a_sel = (((tca2_p0 >> m->bit_a) & 1u) == m->active_level);
    bool b_sel = (((tca2_p0 >> m->bit_b) & 1u) == m->active_level);
    if (a_sel == b_sel) {
        return 0;
    }
    return a_sel ? -1 : 1;
}

/* 分段映射：以零点为界，两侧各自按端点行程归一，clamp ±1000。 */
static int16_t axis_from_cal(const axis_cal_t *cal, uint16_t raw)
{
    int32_t v;
    if (raw > (uint16_t)cal->zero) {
        int32_t span = (int32_t)cal->max_raw - cal->zero;
        v = (span > 0) ? (((int32_t)raw - cal->zero) * AXIS_LIMIT + span / 2) / span : AXIS_LIMIT;
    } else if (raw < (uint16_t)cal->zero) {
        int32_t span = (int32_t)cal->zero - cal->min_raw;
        v = (span > 0) ? -(((int32_t)cal->zero - raw) * AXIS_LIMIT + span / 2) / span : -AXIS_LIMIT;
    } else {
        v = 0;
    }
    if (v > AXIS_LIMIT) {
        v = AXIS_LIMIT;
    } else if (v < -AXIS_LIMIT) {
        v = -AXIS_LIMIT;
    }
    return (int16_t)v;
}

void yjc_input_calib_start_zero(uint32_t duration_ms)
{
    /* UI 侧只投递请求；累计/收敛由采样任务独占，避免跨任务裸共享 */
    atomic_store(&s_zero_req_ms, (duration_ms == 0u) ? AXIS_ZERO_CAPTURE_MS : duration_ms);
    atomic_store(&s_zero_done, false);
    atomic_store(&s_zero_cancel, false);
    atomic_store(&s_zero_req, true);
}

void yjc_input_calib_cancel_zero(void)
{
    atomic_store(&s_zero_cancel, true);
}

bool yjc_input_calib_zero_done(void)
{
    return atomic_load(&s_zero_done);
}

void yjc_input_calib_set_axis_range(uint8_t axis, int16_t min_raw, int16_t max_raw)
{
    if (axis >= YJC_AXIS_COUNT || min_raw >= max_raw) {
        return;
    }
    portENTER_CRITICAL(&s_cal_mux);
    s_cal[axis].min_raw = min_raw;
    s_cal[axis].max_raw = max_raw;
    portEXIT_CRITICAL(&s_cal_mux);
}

void yjc_input_calib_get(uint8_t axis, int16_t *zero, int16_t *min_raw, int16_t *max_raw)
{
    if (axis >= YJC_AXIS_COUNT) {
        return;
    }
    portENTER_CRITICAL(&s_cal_mux);
    int16_t z = s_cal[axis].zero;
    int16_t lo = s_cal[axis].min_raw;
    int16_t hi = s_cal[axis].max_raw;
    portEXIT_CRITICAL(&s_cal_mux);

    if (zero != NULL) {
        *zero = z;
    }
    if (min_raw != NULL) {
        *min_raw = lo;
    }
    if (max_raw != NULL) {
        *max_raw = hi;
    }
}

void yjc_input_calib_get_all(yjc_input_calib_snapshot_t *out)
{
    if (out == NULL) {
        return;
    }
    portENTER_CRITICAL(&s_cal_mux);
    for (uint8_t i = 0; i < YJC_AXIS_COUNT; i++) {
        out->zero[i] = s_cal[i].zero;
        out->min_raw[i] = s_cal[i].min_raw;
        out->max_raw[i] = s_cal[i].max_raw;
    }
    portEXIT_CRITICAL(&s_cal_mux);
}

void yjc_input_calib_set_all(const yjc_input_calib_snapshot_t *in)
{
    if (in == NULL) {
        return;
    }
    portENTER_CRITICAL(&s_cal_mux);
    for (uint8_t i = 0; i < YJC_AXIS_COUNT; i++) {
        s_cal[i].zero = in->zero[i];
        if (in->min_raw[i] < in->max_raw[i]) {
            s_cal[i].min_raw = in->min_raw[i];
            s_cal[i].max_raw = in->max_raw[i];
        }
    }
    portEXIT_CRITICAL(&s_cal_mux);
}

bool yjc_input_calib_is_saved(void)
{
    return atomic_load(&s_cal_saved);
}

/* 零点采集：累计静止样本；完成后置零。返回 true 表示可输出轴值。 */
static bool zero_capture_tick(int64_t now_us, bool adc_ok)
{
    if (atomic_exchange(&s_zero_req, false)) {
        s_axis_filt_valid = false; /* 采集结束后用新样本重新收敛 */
        s_zero_active = true;
        s_zero_start_us = now_us;
        s_zero_n = 0u;
        for (uint8_t i = 0; i < YJC_AXIS_COUNT; i++) {
            s_zero_acc[i] = 0;
        }
        atomic_store(&s_zero_done, false);
    }
    if (!s_zero_active) {
        return true;
    }
    if (atomic_load(&s_zero_cancel)) {
        atomic_store(&s_zero_cancel, false);
        s_zero_active = false;
        atomic_store(&s_zero_done, true);
        return true;
    }
    if (!adc_ok) {
        return false; /* 读失败不污染均值；采集期间轴输出 0 */
    }
    /* 只对回中摇杆（LX/LY/RX/RY，即芯片 CH0–3）采集零点；旋钮是绝对轴 */
    for (uint8_t i = 0; i < AXIS_SELF_CENTER_COUNT; i++) {
        s_zero_acc[i] += s_axis_raw[i];
    }
    s_zero_n++;
    uint32_t duration_ms = atomic_load(&s_zero_req_ms);
    if ((now_us - s_zero_start_us) < (int64_t)duration_ms * 1000) {
        return false;
    }
    if (s_zero_n > 0u) {
        portENTER_CRITICAL(&s_cal_mux);
        for (uint8_t i = 0; i < AXIS_SELF_CENTER_COUNT; i++) {
            s_cal[i].zero = (int16_t)((s_zero_acc[i] + (int64_t)s_zero_n / 2) / (int64_t)s_zero_n);
        }
        portEXIT_CRITICAL(&s_cal_mux);
    }
    s_zero_active = false;
    atomic_store(&s_zero_done, true);
    return true;
}

static void point_capture_tick(int64_t now_us, bool adc_ok)
{
    if (atomic_exchange(&s_point_req, false)) {
        uint8_t axis = (uint8_t)atomic_load(&s_point_req_axis);
        s_point_active = false;
        portENTER_CRITICAL(&s_cal_mux);
        s_point_valid = false;
        portEXIT_CRITICAL(&s_cal_mux);
        if (axis < YJC_AXIS_COUNT) {
            s_point_active = true;
            s_point_axis = axis;
            s_point_start_us = now_us;
            s_point_duration_ms = atomic_load(&s_point_req_ms);
            s_point_acc = 0;
            s_point_n = 0u;
        }
        atomic_store(&s_point_done, false);
    }
    if (!s_point_active) {
        return;
    }
    if (atomic_load(&s_point_cancel)) {
        atomic_store(&s_point_cancel, false);
        s_point_active = false;
        atomic_store(&s_point_done, true);
        return;
    }
    if (adc_ok) {
        s_point_acc += (int32_t)s_axis_raw[s_point_axis];
        s_point_n++;
    }
    if ((now_us - s_point_start_us) < (int64_t)s_point_duration_ms * 1000) {
        return;
    }
    if (s_point_n > 0u) {
        int32_t avg = (s_point_acc + (int32_t)(s_point_n / 2u)) / (int32_t)s_point_n;
        portENTER_CRITICAL(&s_cal_mux);
        s_point_avg = (int16_t)avg;
        s_point_result_axis = s_point_axis;
        s_point_valid = true;
        portEXIT_CRITICAL(&s_cal_mux);
    }
    s_point_active = false;
    atomic_store(&s_point_done, true);
}

static void publish_snapshot(uint32_t now_ms)
{
    unsigned cur = atomic_load_explicit(&s_snap_idx, memory_order_relaxed);
    unsigned next = cur ^ 1u;
    yjc_input_snapshot_t *snap = &s_buf[next];

    for (uint8_t i = 0; i < YJC_KEY_COUNT; i++) {
        snap->keys[i].down = s_keys[i].down;
        snap->keys[i].long_fired = s_keys[i].long_fired;
        snap->keys[i].held_ms = s_keys[i].held_ms;
    }
    for (uint8_t i = 0; i < YJC_SWITCH_COUNT; i++) {
        snap->switches[i] = s_switches[i];
    }
    for (uint8_t i = 0; i < YJC_AXIS_COUNT; i++) {
        snap->axes[i] = s_axes[i];
    }
    snap->seq = ++s_seq;
    snap->ts_ms = now_ms;

    atomic_store_explicit(&s_snap_idx, next, memory_order_release);
}

static void update_health(bool i2c_ok)
{
    if (i2c_ok) {
        s_fail_count = 0;
    } else if (s_fail_count < UINT32_MAX) {
        s_fail_count++;
    }

    bool healthy = s_fail_count < INPUT_FAULT_SAMPLES;
    bool was_healthy = atomic_load_explicit(&s_healthy, memory_order_relaxed);
    if (healthy != was_healthy) {
        atomic_store_explicit(&s_healthy, healthy, memory_order_relaxed);
        if (!healthy) {
            post_input_fault();
        }
    }
}

static void input_tick(void)
{
    int64_t now_us = esp_timer_get_time();
    uint32_t now_ms = (uint32_t)(now_us / 1000);
    bool i2c_ok = true;

    /* 轴：先复制旧值，读失败/中途失败时未更新通道沿用上一拍 */
    uint16_t raw[INPUT_ADC_CHANNELS];
    memcpy(raw, s_raw, sizeof(raw));
    bool adc_ok = input_read_all_fast(raw) == ESP_OK;
    if (adc_ok) {
        memcpy(s_raw, raw, sizeof(s_raw));
    } else {
        i2c_ok = false;
    }
    for (uint8_t i = 0; i < YJC_AXIS_COUNT; i++) {
        s_axis_raw[i] = s_raw[s_axis_map[i].ch];
    }
    if (adc_ok) {
        for (uint8_t i = 0; i < YJC_AXIS_COUNT; i++) {
            int32_t x = (int32_t)s_axis_raw[i] << 8;
            if (!s_axis_filt_valid) {
                s_axis_filt_q8[i] = x;
            } else {
                s_axis_filt_q8[i] += (x - s_axis_filt_q8[i]) / (1 << AXIS_FILTER_SHIFT);
            }
        }
        s_axis_filt_valid = true;
    }

    /* 键/拨杆：TCA1、TCA2 分两次读，一个失败不拖累另一个 */
    bool tca1_ok = false;
    bool tca2_ok = false;
    uint16_t tca1 = s_tca1_ports;
    if (io_read_expanders_fast(&tca1, NULL) == ESP_OK) {
        s_tca1_ports = tca1;
        tca1_ok = true;
    } else {
        i2c_ok = false;
    }
    uint16_t tca2 = s_tca2_ports;
    if (io_read_expanders_fast(NULL, &tca2) == ESP_OK) {
        s_tca2_ports = tca2;
        tca2_ok = true;
    } else {
        i2c_ok = false;
    }

    /* 直连键：View/Menu（Boot 忽略，不做输入语义） */
    uint8_t direct = s_direct_bits;
    if (io_read_direct_keys(&direct) == ESP_OK) {
        s_direct_bits = direct;
    } else {
        i2c_ok = false;
    }

    /* TCA1 P0_0..7 = U/D/L/R/X/Y/A/B，P1_0..3 = L1/L2/R1/R2（按下 = 0）；
     * 本拍读失败则跳过键/拨杆去抖更新，避免陈旧值凑满确认。 */
    if (tca1_ok) {
        for (uint8_t i = 0; i < 8; i++) {
            apply_key(i, ((s_tca1_ports >> i) & 1u) == 0, now_us);
        }
        for (uint8_t i = 0; i < 4; i++) {
            apply_key((uint8_t)(YJC_KEY_L1_ID + i), ((s_tca1_ports >> (8 + i)) & 1u) == 0, now_us);
        }
    }
    apply_key(YJC_KEY_VIEW_ID, (s_direct_bits & 0x01u) != 0, now_us);
    apply_key(YJC_KEY_MENU_ID, (s_direct_bits & 0x02u) != 0, now_us);

    if (tca2_ok) {
        for (uint8_t i = 0; i < YJC_SWITCH_COUNT; i++) {
            int8_t raw_sw = decode_switch(s_tca2_ports & 0x00FFu, i);
            s_switches[i] = deb_i8_update(&s_sw_deb[i], raw_sw, INPUT_DEBOUNCE_SAMPLES);
        }
    }

    if (s_range_axis >= 0 && s_range_axis < YJC_AXIS_COUNT && adc_ok) {
        int16_t r = (int16_t)s_axis_raw[s_range_axis];
        if (r < s_range_min) {
            s_range_min = r;
        }
        if (r > s_range_max) {
            s_range_max = r;
        }
    }
    point_capture_tick(now_us, adc_ok);

    /* 轴映射（s_axis_map）：CH→逻辑轴 + 极性；零点采集期间输出 0 */
    if (zero_capture_tick(now_us, adc_ok)) {
        axis_cal_t cal[YJC_AXIS_COUNT];
        portENTER_CRITICAL(&s_cal_mux);
        memcpy(cal, s_cal, sizeof(cal));
        portEXIT_CRITICAL(&s_cal_mux);

        for (uint8_t i = 0; i < YJC_AXIS_COUNT; i++) {
            int32_t fq = (s_axis_filt_q8[i] + 128) >> 8; /* Q8 四舍五入回 raw */
            if (fq < 0) {
                fq = 0;
            } else if (fq > AXIS_RAW_MAX) {
                fq = AXIS_RAW_MAX;
            }
            uint16_t raw_f = (uint16_t)fq;
            /* 仅回中摇杆、且只在近中位带内慢跟踪（±1 码/拍）；带外一律不跟，避免吃掉杆量 */
            if (adc_ok && i < AXIS_SELF_CENTER_COUNT) {
                int32_t diff = (int32_t)raw_f - cal[i].zero;
                if (diff <= AXIS_ZERO_TRACK_BAND && diff >= -AXIS_ZERO_TRACK_BAND && diff != 0) {
                    cal[i].zero = (int16_t)(cal[i].zero + ((diff > 0) ? 1 : -1));
                }
            }
            int16_t v = axis_from_cal(&cal[i], raw_f);
            int16_t signed_v = (int16_t)(s_axis_map[i].sign * v);
            if (i >= YJC_AXIS_KNOB_L) {
                /* 绝对旋钮改单极：[-1000,+1000] → [0,1000]（左端 0 / 右端 1000） */
                s_axes[i] = (int16_t)((signed_v + AXIS_LIMIT) / 2);
            } else {
                s_axes[i] = signed_v;
            }
        }

        portENTER_CRITICAL(&s_cal_mux);
        for (uint8_t i = 0; i < YJC_AXIS_COUNT; i++) {
            s_cal[i].zero = cal[i].zero;
        }
        portEXIT_CRITICAL(&s_cal_mux);
    } else {
        for (uint8_t i = 0; i < YJC_AXIS_COUNT; i++) {
            s_axes[i] = 0;
        }
    }

    update_health(i2c_ok);
    publish_snapshot(now_ms);
}

static void input_task(void *arg)
{
    (void)arg;
    TickType_t next = xTaskGetTickCount();
    for (;;) {
        input_tick();
        vTaskDelayUntil(&next, pdMS_TO_TICKS(INPUT_PERIOD_MS));
    }
}

void yjc_input_calib_begin_range(uint8_t axis)
{
    if (axis >= YJC_AXIS_COUNT) {
        return;
    }
    portENTER_CRITICAL(&s_cal_mux);
    s_range_axis = (int8_t)axis;
    s_range_min = 4095;
    s_range_max = 0;
    portEXIT_CRITICAL(&s_cal_mux);
}

void yjc_input_calib_end_range(uint8_t axis, int16_t *min_raw, int16_t *max_raw)
{
    if (axis >= YJC_AXIS_COUNT) {
        return;
    }
    portENTER_CRITICAL(&s_cal_mux);
    int16_t mn = s_range_min;
    int16_t mx = s_range_max;
    s_range_axis = -1;
    portEXIT_CRITICAL(&s_cal_mux);
    if (mn > mx) {
        mn = 4095;
        mx = 0;
    }
    if (min_raw != NULL) {
        *min_raw = mn;
    }
    if (max_raw != NULL) {
        *max_raw = mx;
    }
}

void yjc_input_calib_start_point(uint8_t axis, uint32_t duration_ms)
{
    atomic_store(&s_point_req_axis, axis);
    atomic_store(&s_point_req_ms, (duration_ms == 0u) ? 200u : duration_ms);
    atomic_store(&s_point_cancel, false);
    atomic_store(&s_point_done, false);
    atomic_store(&s_point_req, true);
}

void yjc_input_calib_cancel_point(void)
{
    atomic_store(&s_point_cancel, true);
}

bool yjc_input_calib_point_done(void)
{
    return atomic_load(&s_point_done);
}

bool yjc_input_calib_point_get(uint8_t axis, int16_t *raw_avg)
{
    bool ok = false;
    int16_t v = 0;
    portENTER_CRITICAL(&s_cal_mux);
    if (s_point_valid && s_point_result_axis == axis) {
        v = s_point_avg;
        ok = true;
    }
    portEXIT_CRITICAL(&s_cal_mux);
    if (raw_avg != NULL) {
        *raw_avg = v;
    }
    return ok;
}

esp_err_t yjc_input_calib_save(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(YJC_NVS_CFG, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    for (uint8_t i = 0; i < YJC_AXIS_COUNT; i++) {
        char key[8];
        int16_t v[3];
        portENTER_CRITICAL(&s_cal_mux);
        v[0] = s_cal[i].zero;
        v[1] = s_cal[i].min_raw;
        v[2] = s_cal[i].max_raw;
        portEXIT_CRITICAL(&s_cal_mux);
        snprintf(key, sizeof(key), "cal%u", (unsigned)i);
        err = nvs_set_blob(h, key, v, sizeof(v));
        if (err != ESP_OK) {
            break;
        }
    }
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    if (err == ESP_OK) {
        atomic_store(&s_cal_saved, true);
    }
    return err;
}

esp_err_t yjc_input_calib_load(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(YJC_NVS_CFG, NVS_READONLY, &h);
    if (err != ESP_OK) {
        return err;
    }
    bool found = false;
    portENTER_CRITICAL(&s_cal_mux);
    for (uint8_t i = 0; i < YJC_AXIS_COUNT; i++) {
        char key[8];
        int16_t v[3];
        size_t len = sizeof(v);
        snprintf(key, sizeof(key), "cal%u", (unsigned)i);
        if (nvs_get_blob(h, key, v, &len) == ESP_OK && len == sizeof(v) && v[1] < v[2]) {
            s_cal[i].zero = v[0];
            s_cal[i].min_raw = v[1];
            s_cal[i].max_raw = v[2];
            found = true;
        }
    }
    portEXIT_CRITICAL(&s_cal_mux);
    nvs_close(h);
    if (found) {
        atomic_store(&s_cal_saved, true);
    }
    return ESP_OK;
}

esp_err_t yjc_input_service_init(void)
{
    if (s_inited) {
        return ESP_OK;
    }
    esp_err_t err = yjc_input_init();
    if (err != ESP_OK) {
        return err;
    }
    err = yjc_io_init();
    if (err != ESP_OK) {
        return err;
    }

    memset(s_keys, 0, sizeof(s_keys));
    memset(s_sw_deb, 0, sizeof(s_sw_deb));
    memset(s_switches, 0, sizeof(s_switches));
    for (uint8_t i = 0; i < INPUT_ADC_CHANNELS; i++) {
        s_raw[i] = 2048u;
    }
    s_tca1_ports = 0xFFFF;
    s_tca2_ports = 0xFFFF;
    s_direct_bits = 0;
    s_fail_count = 0;
    s_seq = 0;
    memset(s_buf, 0, sizeof(s_buf));
    atomic_store(&s_snap_idx, 0);
    atomic_store(&s_healthy, true);
    atomic_store(&s_started, false);
    s_task = NULL;
    /* 上电自动零点采集；仅首次 init 投递，重复 init 不得重启采集 */
    yjc_input_calib_start_zero(AXIS_ZERO_CAPTURE_MS);
    s_inited = true;
    return ESP_OK;
}

esp_err_t yjc_input_service_start(void)
{
    if (s_task) {
        return ESP_OK;
    }
    if (!s_inited) {
        return ESP_ERR_INVALID_STATE;
    }
    if (xTaskCreatePinnedToCore(input_task, INPUT_TASK_NAME, INPUT_TASK_STACK, NULL, INPUT_TASK_PRIO, &s_task,
                                INPUT_TASK_CORE) != pdPASS) {
        s_task = NULL;
        return ESP_ERR_NO_MEM;
    }
    atomic_store(&s_started, true);
    return ESP_OK;
}

bool yjc_input_snapshot(yjc_input_snapshot_t *out)
{
    if (!out) {
        return false;
    }
    unsigned idx = atomic_load_explicit(&s_snap_idx, memory_order_acquire);
    *out = s_buf[idx];
    return atomic_load_explicit(&s_started, memory_order_relaxed);
}

bool yjc_input_get_snapshot(yjc_input_snapshot_t *out)
{
    return yjc_input_snapshot(out);
}

int16_t yjc_input_axis(uint8_t id)
{
    if (id >= YJC_AXIS_COUNT) {
        return 0;
    }
    unsigned idx = atomic_load_explicit(&s_snap_idx, memory_order_acquire);
    return s_buf[idx].axes[id];
}

int8_t yjc_input_switch(uint8_t idx)
{
    if (idx >= YJC_SWITCH_COUNT) {
        return 0;
    }
    unsigned idx_snap = atomic_load_explicit(&s_snap_idx, memory_order_acquire);
    return s_buf[idx_snap].switches[idx];
}

void yjc_input_get_raw_axes(uint16_t out[YJC_AXIS_COUNT])
{
    if (out == NULL) {
        return;
    }
    for (uint8_t i = 0; i < YJC_AXIS_COUNT; i++) {
        out[i] = s_axis_raw[i];
    }
}

bool yjc_input_key(uint8_t id, yjc_key_state_t *out)
{
    if (!out || id >= YJC_KEY_COUNT) {
        return false;
    }
    unsigned idx = atomic_load_explicit(&s_snap_idx, memory_order_acquire);
    *out = s_buf[idx].keys[id];
    return true;
}

bool yjc_input_healthy(void)
{
    return atomic_load_explicit(&s_healthy, memory_order_relaxed);
}
