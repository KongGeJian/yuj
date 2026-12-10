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

ESP_EVENT_DEFINE_BASE(YJC_EVENT_INPUT);

/* ---- 服务常量 ---- */
#define INPUT_TASK_NAME        "svc_input"
#define INPUT_TASK_PRIO        20
#define INPUT_TASK_STACK       4096
#define INPUT_TASK_CORE        1
#define INPUT_PERIOD_MS        4
#define INPUT_DEBOUNCE_SAMPLES 2 /* 轮询组：连续 2 拍一致才生效（8ms） */
#define INPUT_DIRECT_SAMPLES   3 /* 直连键：再叠加 1 次确认（12ms） */
#define INPUT_LONG_PRESS_MS    600
#define INPUT_FAULT_SAMPLES    3 /* I2C 连续失败 ≥3 拍 → unhealthy */

/* ---- 轴：raw 12bit → ±1000。零/行程暂用中点常量，Task 3 换成实测校准值 ---- */
#define AXIS_ZERO_RAW 2048
#define AXIS_SPAN_RAW 2048 /* 半程码值：满偏 ≈ ±1000 */
#define AXIS_LIMIT    1000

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

static uint16_t s_raw[INPUT_ADC_CHANNELS]; /* 最近一次成功读到的原始码值 */
static uint16_t s_tca1_ports = 0xFFFF;     /* 上电全高：无键按下、拨杆中位 */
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
 * 拨杆解码：TCA2 P0 每位对一根杆（board.h：4 杆 × 2 输入占 P0_0..P0_7），
 * 2-3-3-2 布局按 3 档编码：A 侧低 → -1、B 侧低 → +1、双高（中位）→ 0。
 * 双低视作异常/未接，按 0 处理；2 档杆未接的那一输入恒高，故只出 0 与单侧。
 */
static int8_t decode_switch(uint16_t tca2_p0, uint8_t idx)
{
    uint8_t a = (uint8_t)((tca2_p0 >> (idx * 2)) & 1u);
    uint8_t b = (uint8_t)((tca2_p0 >> (idx * 2 + 1)) & 1u);
    if (a == 0 && b != 0) {
        return -1;
    }
    if (a != 0 && b == 0) {
        return 1;
    }
    return 0;
}

static int16_t axis_from_raw(uint16_t raw)
{
    int32_t v = ((int32_t)raw - AXIS_ZERO_RAW) * 1000 / AXIS_SPAN_RAW;
    if (v > AXIS_LIMIT) {
        v = AXIS_LIMIT;
    } else if (v < -AXIS_LIMIT) {
        v = -AXIS_LIMIT;
    }
    return (int16_t)v;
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
    if (input_read_all_fast(raw) == ESP_OK) {
        memcpy(s_raw, raw, sizeof(s_raw));
    } else {
        i2c_ok = false;
    }

    /* 键/拨杆：TCA1、TCA2 分两次读，一个失败不拖累另一个 */
    uint16_t tca1 = s_tca1_ports;
    if (io_read_expanders(&tca1, NULL) == ESP_OK) {
        s_tca1_ports = tca1;
    } else {
        i2c_ok = false;
    }
    uint16_t tca2 = s_tca2_ports;
    if (io_read_expanders(NULL, &tca2) == ESP_OK) {
        s_tca2_ports = tca2;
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

    /* TCA1 P0_0..7 = U/D/L/R/X/Y/A/B，P1_0..3 = L1/L2/R1/R2（按下 = 0） */
    for (uint8_t i = 0; i < 8; i++) {
        apply_key(i, ((s_tca1_ports >> i) & 1u) == 0, now_us);
    }
    for (uint8_t i = 0; i < 4; i++) {
        apply_key((uint8_t)(YJC_KEY_L1_ID + i), ((s_tca1_ports >> (8 + i)) & 1u) == 0, now_us);
    }
    apply_key(YJC_KEY_VIEW_ID, (s_direct_bits & 0x01u) != 0, now_us);
    apply_key(YJC_KEY_MENU_ID, (s_direct_bits & 0x02u) != 0, now_us);

    for (uint8_t i = 0; i < YJC_SWITCH_COUNT; i++) {
        int8_t raw_sw = decode_switch(s_tca2_ports & 0x00FFu, i);
        s_switches[i] = deb_i8_update(&s_sw_deb[i], raw_sw, INPUT_DEBOUNCE_SAMPLES);
    }

    /* ADS7828 CH0..5 → LX/LY/RX/RY/KNOB_L/KNOB_R */
    for (uint8_t i = 0; i < YJC_AXIS_COUNT; i++) {
        s_axes[i] = axis_from_raw(s_raw[i]);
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
        s_raw[i] = AXIS_ZERO_RAW;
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
