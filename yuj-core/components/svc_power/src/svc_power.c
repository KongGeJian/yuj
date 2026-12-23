#include "svc_power.h"

#include <stdatomic.h>
#include <string.h>

#include "board.h"
#include "esp_event.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal_io.h"
#include "hal_power.h"
#include "nvs.h"
#include "svc_storage.h"
#include "yjc_events.h"

ESP_EVENT_DEFINE_BASE(YJC_EVENT_POWER);

static const char *TAG = "svc_power";

/* ---- 服务常量 ---- */
#define POWER_TASK_NAME  "svc_power"
#define POWER_TASK_PRIO  4
#define POWER_TASK_STACK 3072
#define POWER_TASK_CORE  0
#define POWER_PERIOD_MS  50

/* ---- 充电状态机 ---- */
#define POWER_DEBOUNCE_N      3  /* 连续 3 拍一致才切换 */
#define POWER_LED_WINDOW_N    30 /* 30 × 50ms = 1.5s */
#define POWER_LED_BLINK_EDGES 2  /* 窗口内真实翻转 ≥2 次 → LED 正在闪烁 */
#define POWER_FULL_MV         8300

/* board.h：当前板 P1_4 未接 STDBY（实为 EXT_IO#2）；改板接入后置 1 启用低有效判满。 */
#ifndef YJC_POWER_STDBY_CONNECTED
#define YJC_POWER_STDBY_CONNECTED 0
#endif

/* ---- 电量 ---- */
#define POWER_BATT_DIV       2 /* 每 2 拍采样 = 100ms */
#define POWER_BATT_MEDIAN_N  5
#define POWER_BATT_EMA_SHIFT 2    /* α = 1/4 */
#define POWER_LEVEL_MIN_MV   6000 /* <6.0V → 0% */
#define POWER_LEVEL_FULL_MV  8200 /* ≥8.2V → 100%，满电平台更直观 */
#define POWER_LEVEL_SPAN_MV  (POWER_LEVEL_FULL_MV - POWER_LEVEL_MIN_MV)
#define POWER_LOW_MV         6400
#define POWER_LOW_CLEAR_MV   6500 /* 0.1V 回差 */
#define POWER_CRIT_MV        6100
#define POWER_CRIT_CLEAR_MV  6200 /* 0.1V 回差 */

/* 电池电压单点标定（Q16，1.0 = 65536）。首件可调电源实测 6.0–8.4V 共 8 点，
 * 未标定读数乘 1.02478 后误差 ≤45mV；NVS cfg/bat_cal 可覆盖。 */
#define POWER_BAT_CAL_MIN_Q16 32768  /* 0.5× */
#define POWER_BAT_CAL_MAX_Q16 131072 /* 2.0× */

/* ---- 运行态（仅电源任务写） ---- */
static yjc_charge_state_t s_charge;
static yjc_charge_state_t s_cand;
static uint8_t s_cand_n;

static bool s_led_hist[POWER_LED_WINDOW_N];
static uint8_t s_led_pos;
static bool s_led_seen;

static atomic_int s_bat_cal_q16 = YJC_POWER_BAT_CAL_DEFAULT_Q16;
static atomic_bool s_bat_cal_saved;

static int32_t s_med_buf[POWER_BATT_MEDIAN_N];
static uint8_t s_med_pos;
static uint8_t s_med_n;
static int32_t s_ema_mv;
static bool s_ema_seen;

static uint16_t s_mv;
static uint8_t s_level;
static bool s_low;
static bool s_critical;

static uint32_t s_tick;
static uint32_t s_seq;
static uint8_t s_raw_status;

/* ---- 快照双缓冲 ---- */
static yjc_power_snapshot_t s_buf[2];
static atomic_uint s_snap_idx;
static atomic_bool s_started;
static bool s_inited;
static TaskHandle_t s_task;

static bool stdby_full(uint8_t p1)
{
#if YJC_POWER_STDBY_CONNECTED
    return ((p1 >> BOARD_TCA2_P1_TP5100_STDBY) & 1u) == 0u;
#else
    (void)p1;
    return false;
#endif
}

static void led_history_push(bool led_low)
{
    if (!s_led_seen) {
        for (uint8_t i = 0; i < POWER_LED_WINDOW_N; i++) {
            s_led_hist[i] = led_low;
        }
        s_led_pos = 0;
        s_led_seen = true;
        return;
    }
    s_led_pos = (uint8_t)((s_led_pos + 1u) % POWER_LED_WINDOW_N);
    s_led_hist[s_led_pos] = led_low;
}

/* 最近 1.5s 内按时间顺序统计相邻样本翻转次数（s_led_pos 是最新样本，pos+1 最旧）。 */
static uint8_t led_edge_count(void)
{
    uint8_t edges = 0;
    for (uint8_t i = 0; i + 1u < POWER_LED_WINDOW_N; i++) {
        uint8_t prev = (uint8_t)((s_led_pos + 1u + i) % POWER_LED_WINDOW_N);
        uint8_t cur = (uint8_t)((s_led_pos + 2u + i) % POWER_LED_WINDOW_N);
        if (s_led_hist[prev] != s_led_hist[cur]) {
            edges++;
        }
    }
    return edges;
}

/* 优先级 FAST > FULL > FAULT > SLOW > NONE。
 * 注意：
 * 1. PD 9V 下 IP2326 输入 OVP 停机、LED 闪烁，不能因此把 TP5100 快充误判为故障；
 * 2. TP5100 失电时 CHRG 引脚被内部 ESD 钳位，TCA 上拉经 D3 将 P1_1 拉低（无充电
 *    时 P1=0xFD），不能单凭 CHRG 低判 FAST；以 IP2326 LED 闪烁（9V/12V 必进 OVP）
 *    作为快充档 VBUS 存在的佐证；
 * 3. 电池达到满电电压时优先判 FULL，避免快充停充后 IP2326 OVP 闪烁被判成 FAULT。 */
static yjc_charge_state_t decode_charge(uint8_t p1, bool chrg_low, bool led_low, uint8_t led_edges)
{
    /* 一个亮灭周期产生 2 个边沿；慢充拔电时 LED 从亮变灭只有 1 个边沿，不能算闪烁。 */
    bool led_blinking = led_edges >= POWER_LED_BLINK_EDGES;
    bool full = stdby_full(p1) || s_mv >= POWER_FULL_MV;
    if (chrg_low) {
        if (led_blinking) {
            return YJC_CHARGE_FAST;
        }
        return full ? YJC_CHARGE_FULL : YJC_CHARGE_NONE;
    }
    if (full) {
        return YJC_CHARGE_FULL;
    }
    if (led_blinking) {
        return YJC_CHARGE_FAULT;
    }
    if (led_low) {
        return YJC_CHARGE_SLOW;
    }
    return YJC_CHARGE_NONE;
}

static bool charge_tick(void)
{
    uint8_t p1 = 0;
    if (io_read_charge_status(&p1) != ESP_OK) {
        return false; /* I2C 失败：保持上一稳定态 */
    }
    s_raw_status = p1;

    bool chrg_low = ((p1 >> BOARD_TCA2_P1_TP5100_CHRG) & 1u) == 0u;
    bool led_low = ((p1 >> BOARD_TCA2_P1_IP2326_LED) & 1u) == 0u;
    led_history_push(led_low);

    yjc_charge_state_t raw = decode_charge(p1, chrg_low, led_low, led_edge_count());
    if (raw == s_charge) {
        s_cand = raw;
        s_cand_n = 0;
        return false;
    }
    if (raw == s_cand) {
        if (s_cand_n < UINT8_MAX) {
            s_cand_n++;
        }
    } else {
        s_cand = raw;
        s_cand_n = 1;
    }
    if (s_cand_n >= POWER_DEBOUNCE_N) {
        s_charge = raw;
        s_cand_n = 0;
        return true;
    }
    return false;
}

static int32_t median_push(int32_t v)
{
    s_med_buf[s_med_pos] = v;
    s_med_pos = (uint8_t)((s_med_pos + 1u) % POWER_BATT_MEDIAN_N);
    if (s_med_n < POWER_BATT_MEDIAN_N) {
        s_med_n++;
    }

    int32_t sorted[POWER_BATT_MEDIAN_N];
    for (uint8_t i = 0; i < s_med_n; i++) {
        sorted[i] = s_med_buf[i];
    }
    for (uint8_t i = 1; i < s_med_n; i++) {
        int32_t key = sorted[i];
        int8_t j = (int8_t)i - 1;
        while (j >= 0 && sorted[j] > key) {
            sorted[j + 1] = sorted[j];
            j--;
        }
        sorted[j + 1] = key;
    }
    return sorted[s_med_n / 2u];
}

static uint8_t level_from_mv(uint16_t mv)
{
    int32_t lv = ((int32_t)mv - POWER_LEVEL_MIN_MV) * 100 / POWER_LEVEL_SPAN_MV;
    if (lv < 0) {
        lv = 0;
    } else if (lv > 100) {
        lv = 100;
    }
    return (uint8_t)lv;
}

static int32_t bat_cal_apply(int32_t mv_raw)
{
    int32_t out =
        (int32_t)(((int64_t)mv_raw * atomic_load_explicit(&s_bat_cal_q16, memory_order_relaxed) + (1 << 15)) >> 16);
    return (out < 0) ? 0 : out;
}

static void bat_cal_load(void)
{
    int32_t cal = YJC_POWER_BAT_CAL_DEFAULT_Q16;
    const char *src = "default";
    nvs_handle_t h;
    if (nvs_open(YJC_NVS_CFG, NVS_READONLY, &h) == ESP_OK) {
        int32_t v = 0;
        if (nvs_get_i32(h, YJC_NVS_KEY_BAT_CAL, &v) == ESP_OK && v >= POWER_BAT_CAL_MIN_Q16 &&
            v <= POWER_BAT_CAL_MAX_Q16) {
            cal = v;
            src = "nvs";
            atomic_store_explicit(&s_bat_cal_saved, true, memory_order_relaxed);
        }
        nvs_close(h);
    }
    atomic_store_explicit(&s_bat_cal_q16, cal, memory_order_relaxed);
    ESP_LOGI(TAG, "battery cal: scale_q16=%ld (%s)", (long)cal, src);
}

static void battery_tick(bool *level_changed, bool *low_edge, bool *critical_edge)
{
    int mv_raw = 0;
    if (power_read_battery_mv(&mv_raw) != ESP_OK) {
        return; /* 读失败：保持上一电量 */
    }
    int32_t med = median_push(bat_cal_apply(mv_raw));

    if (!s_ema_seen) {
        s_ema_mv = med;
        s_ema_seen = true;
    } else {
        s_ema_mv += (med - s_ema_mv) / (1 << POWER_BATT_EMA_SHIFT);
    }
    if (s_ema_mv < 0) {
        s_ema_mv = 0;
    } else if (s_ema_mv > UINT16_MAX) {
        s_ema_mv = UINT16_MAX;
    }
    s_mv = (uint16_t)s_ema_mv;

    uint8_t level = level_from_mv(s_mv);
    if (level != s_level) {
        s_level = level;
        *level_changed = true;
    }

    bool critical = s_critical;
    if (s_mv <= POWER_CRIT_MV) {
        critical = true;
    } else if (s_mv > POWER_CRIT_CLEAR_MV) {
        critical = false;
    }

    bool low = s_low;
    if (s_mv <= POWER_LOW_MV) {
        low = true;
    } else if (s_mv > POWER_LOW_CLEAR_MV) {
        low = false;
    }
    if (critical) {
        low = true; /* 严重低电必然同时低电 */
    }

    *critical_edge = critical && !s_critical;
    *low_edge = low && !s_low;
    s_critical = critical;
    s_low = low;
}

static void publish_snapshot(void)
{
    unsigned cur = atomic_load_explicit(&s_snap_idx, memory_order_relaxed);
    unsigned next = cur ^ 1u;
    yjc_power_snapshot_t *snap = &s_buf[next];

    snap->charge = s_charge;
    snap->mv = s_mv;
    snap->level = s_level;
    snap->low = s_low;
    snap->critical = s_critical;
    snap->raw_status = s_raw_status;
    snap->seq = ++s_seq;

    atomic_store_explicit(&s_snap_idx, next, memory_order_release);
}

static void post_power_event(int32_t event_id)
{
    yjc_power_event_t evt = {
        .charge_state = (uint8_t)s_charge,
        .level = s_level,
        .mv = s_mv,
    };
    /* 实时任务：不等待；默认事件循环不存在时静默丢弃 */
    (void)esp_event_post(YJC_EVENT_POWER, event_id, &evt, sizeof(evt), 0);
}

static void power_tick(void)
{
    bool charge_changed = charge_tick();

    bool level_changed = false;
    bool low_edge = false;
    bool critical_edge = false;
    if ((s_tick & 1u) == 0u) {
        battery_tick(&level_changed, &low_edge, &critical_edge);
    }
    s_tick++;

    publish_snapshot();

    if (charge_changed) {
        post_power_event(YJC_CHARGE_CHANGED);
    }
    if (level_changed) {
        post_power_event(YJC_BATT_LEVEL);
    }
    if (low_edge) {
        post_power_event(YJC_BATT_LOW);
    }
    if (critical_edge) {
        post_power_event(YJC_BATT_CRITICAL);
    }
}

static void power_task(void *arg)
{
    (void)arg;
    TickType_t next = xTaskGetTickCount();
    for (;;) {
        power_tick();
        vTaskDelayUntil(&next, pdMS_TO_TICKS(POWER_PERIOD_MS));
    }
}

esp_err_t yjc_power_service_init(void)
{
    if (s_inited) {
        return ESP_OK;
    }
    esp_err_t err = yjc_power_init();
    if (err != ESP_OK) {
        return err;
    }
    bat_cal_load();

    s_charge = YJC_CHARGE_NONE;
    s_raw_status = 0u;
    s_cand = YJC_CHARGE_NONE;
    s_cand_n = 0;
    memset(s_led_hist, 0, sizeof(s_led_hist));
    s_led_pos = 0;
    s_led_seen = false;
    memset(s_med_buf, 0, sizeof(s_med_buf));
    s_med_pos = 0;
    s_med_n = 0;
    s_ema_mv = 0;
    s_ema_seen = false;
    s_mv = 0;
    s_level = 0;
    s_low = false;
    s_critical = false;
    s_tick = 0;
    s_seq = 0;
    memset(s_buf, 0, sizeof(s_buf));
    atomic_store(&s_snap_idx, 0);
    atomic_store(&s_started, false);
    s_task = NULL;
    s_inited = true;
    return ESP_OK;
}

esp_err_t yjc_power_service_start(void)
{
    if (s_task) {
        return ESP_OK;
    }
    if (!s_inited) {
        return ESP_ERR_INVALID_STATE;
    }
    if (xTaskCreatePinnedToCore(power_task, POWER_TASK_NAME, POWER_TASK_STACK, NULL, POWER_TASK_PRIO, &s_task,
                                POWER_TASK_CORE) != pdPASS) {
        s_task = NULL;
        return ESP_ERR_NO_MEM;
    }
    atomic_store(&s_started, true);
    return ESP_OK;
}

bool yjc_power_snapshot(yjc_power_snapshot_t *out)
{
    if (!out) {
        return false;
    }
    unsigned idx = atomic_load_explicit(&s_snap_idx, memory_order_acquire);
    *out = s_buf[idx];
    return atomic_load_explicit(&s_started, memory_order_relaxed);
}

int32_t yjc_power_bat_cal_get(void)
{
    return atomic_load_explicit(&s_bat_cal_q16, memory_order_relaxed);
}

bool yjc_power_bat_cal_is_saved(void)
{
    return atomic_load_explicit(&s_bat_cal_saved, memory_order_relaxed);
}

esp_err_t yjc_power_bat_cal_set(int32_t q16)
{
    if (q16 < POWER_BAT_CAL_MIN_Q16 || q16 > POWER_BAT_CAL_MAX_Q16) {
        return ESP_ERR_INVALID_ARG;
    }
    nvs_handle_t h;
    esp_err_t err = nvs_open(YJC_NVS_CFG, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_i32(h, YJC_NVS_KEY_BAT_CAL, q16);
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    if (err == ESP_OK) {
        atomic_store_explicit(&s_bat_cal_q16, q16, memory_order_relaxed);
        atomic_store_explicit(&s_bat_cal_saved, true, memory_order_relaxed);
    }
    return err;
}
