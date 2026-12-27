#include "svc_power.h"

#include <stdatomic.h>
#include <string.h>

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
#define POWER_DEBOUNCE_N    40u   /* 路径判据连续 40 拍 × 50ms = 2s 一致才切换 */
#define POWER_LED_STABLE_MS 1500u /* IP LED 持续不变 ≥1.5s 视为稳定；期间翻转 = 闪烁 */
/* 快充抬压补偿（仅用于电量/低电/UI 电压估算，不参与 FULL 判定）：
 * 抬压 ∝ 充电电流——TP5100 CC 2A 实测 ≈390mV；慢充实测无抬压；CV 段电流下降不建模
 * （CV 期间显示偏保守，停充后按实测电压判 FULL）。 */
#define POWER_CHG_COMP_FAST_MV 390u
/* 满电（与充电路径解耦，用实测电压）：停充态 ≥8.30V 持续 5s 置 FULL，<8.20V 退出（滞回） */
#define POWER_FULL_ENTER_MV 8300u
#define POWER_FULL_EXIT_MV  8200u
#define POWER_FULL_HOLD_MS  5000u

/* ---- 电量 ---- */
#define POWER_BATT_DIV       2 /* 每 2 拍采样 = 100ms */
#define POWER_BATT_PERIOD_MS (POWER_PERIOD_MS * POWER_BATT_DIV)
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
static yjc_charge_state_t s_charge; /* 对外有效态：s_full ? FULL : s_path */
static yjc_charge_state_t s_path;   /* 去抖后的充电路径态（FAST/SLOW/NONE/FAULT） */
static yjc_charge_state_t s_cand;
static uint8_t s_cand_n;

static bool s_led_last;
static uint32_t s_led_stable_ms;
static bool s_led_seen;

static atomic_int s_bat_cal_q16 = YJC_POWER_BAT_CAL_DEFAULT_Q16;
static atomic_bool s_bat_cal_saved;

static int32_t s_med_buf[POWER_BATT_MEDIAN_N];
static uint8_t s_med_pos;
static uint8_t s_med_n;
static int32_t s_ema_mv;
static bool s_ema_seen;

static uint16_t s_mv;
static uint16_t s_mv_est;
static uint16_t s_rest_mv; /* 最近一次非快充实测电压（下一次插快充的静置基线） */
static uint16_t s_fast_base_mv;
static uint8_t s_raw_path; /* 去抖前的实时路径态（抬压补偿/满电保持判定用） */
static bool s_full;
static uint32_t s_full_hold_ms;
static uint8_t s_level;
static bool s_low;
static bool s_critical;

static uint32_t s_tick;
static uint32_t s_seq;
static uint8_t s_raw_status;
static bool s_chrg_low;
static bool s_ip_led_low;
static bool s_pg_low;

/* ---- 快照双缓冲 ---- */
static yjc_power_snapshot_t s_buf[2];
static atomic_uint s_snap_idx;
static atomic_bool s_started;
static bool s_inited;
static TaskHandle_t s_task;

/* 充电路径判据（2026-12-27 实测口径，只看硬件状态脚、不含电压）：
 *   FAST  = PG 低 && CHRG 低                 —— PD 9V/12V 协商成功且 TP5100 充电中（IP LED 闪烁属 OVP 预期）
 *   SLOW  = PG 高 && IP LED 稳定低           —— IP2326 充电中（5V 慢充）
 *   NONE  = PG 高 && CHRG 高 && IP LED 稳定高 —— 无充电
 *   FAULT = 其余（IP LED 闪烁既非稳定低也非稳定高；含 IP2326 故障闪烁、PD 9V 未充电等）
 * 满电 FULL 由 battery_tick 独立按停充态实测电压 + 滞回判定，不在此处。 */
static yjc_charge_state_t decode_path(bool pg_low, bool chrg_low, bool led_low, bool led_stable)
{
    bool led_steady_low = led_low && led_stable;
    bool led_steady_high = !led_low && led_stable;
    if (pg_low && chrg_low) {
        return YJC_CHARGE_FAST;
    }
    if (!pg_low && led_steady_low) {
        return YJC_CHARGE_SLOW;
    }
    if (!pg_low && !chrg_low && led_steady_high) {
        return YJC_CHARGE_NONE;
    }
    return YJC_CHARGE_FAULT;
}

static void charge_path_tick(void)
{
    io_charge_bits_t bits;
    if (io_read_charge_bits(&bits) != ESP_OK) {
        return; /* I2C 失败：保持上一稳定态 */
    }
    s_raw_status = bits.raw;
    s_chrg_low = bits.chrg_low;
    s_ip_led_low = bits.ip_led_low;
    s_pg_low = bits.pg_low;

    bool chrg_low = bits.chrg_low;
    bool led_low = bits.ip_led_low;

    /* IP LED 稳定计时：首次上电视为已稳定，翻转清零，持续 1.5s 不变才算稳定 */
    if (!s_led_seen) {
        s_led_last = led_low;
        s_led_stable_ms = POWER_LED_STABLE_MS;
        s_led_seen = true;
    } else if (led_low != s_led_last) {
        s_led_last = led_low;
        s_led_stable_ms = 0;
    } else if (s_led_stable_ms < POWER_LED_STABLE_MS) {
        s_led_stable_ms += POWER_PERIOD_MS;
    }
    bool led_stable = s_led_stable_ms >= POWER_LED_STABLE_MS;

    yjc_charge_state_t raw = decode_path(bits.pg_low, chrg_low, led_low, led_stable);
    if (raw == YJC_CHARGE_FAST && s_raw_path != YJC_CHARGE_FAST) {
        s_fast_base_mv = (s_rest_mv >= 4000u) ? s_rest_mv : 0u; /* 插前静置基线 */
    }
    s_raw_path = (uint8_t)raw;

    /* 路径 2s 去抖 */
    if (raw == s_path) {
        s_cand = raw;
        s_cand_n = 0;
        return;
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
        s_path = raw;
        s_cand_n = 0;
    }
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
    if (s_raw_path != YJC_CHARGE_FAST) {
        s_rest_mv = s_mv; /* 非快充时的实测值作为下一次插快充的静置基线 */
    }

    /* 电量估算：快充固定扣除抬压 390mV，慢充不补偿；充电中不低于插前基线（SOC 不回落） */
    uint16_t comp = (s_raw_path == YJC_CHARGE_FAST) ? POWER_CHG_COMP_FAST_MV : 0u;
    s_mv_est = (s_mv > comp) ? (uint16_t)(s_mv - comp) : 0u;
    if (s_raw_path == YJC_CHARGE_FAST && s_fast_base_mv >= 4000u && s_mv_est < s_fast_base_mv) {
        s_mv_est = s_fast_base_mv;
    }

    /* 满电：与充电路径解耦，按停充态实测电压 + 滞回（8.30V 持续 5s 置位，<8.20V 清除） */
    bool charging = (s_raw_path == YJC_CHARGE_FAST || s_raw_path == YJC_CHARGE_SLOW);
    if (s_full) {
        if (s_mv < POWER_FULL_EXIT_MV) {
            s_full = false;
        }
    } else if (!charging && s_mv >= POWER_FULL_ENTER_MV) {
        if (s_full_hold_ms < POWER_FULL_HOLD_MS) {
            s_full_hold_ms += POWER_BATT_PERIOD_MS;
        }
        if (s_full_hold_ms >= POWER_FULL_HOLD_MS) {
            s_full = true;
        }
    } else {
        s_full_hold_ms = 0;
    }

    uint8_t level = level_from_mv(s_mv_est);
    if (level != s_level) {
        s_level = level;
        *level_changed = true;
    }

    bool critical = s_critical;
    if (s_mv_est <= POWER_CRIT_MV) {
        critical = true;
    } else if (s_mv_est > POWER_CRIT_CLEAR_MV) {
        critical = false;
    }

    bool low = s_low;
    if (s_mv_est <= POWER_LOW_MV) {
        low = true;
    } else if (s_mv_est > POWER_LOW_CLEAR_MV) {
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
    snap->mv_est = s_mv_est;
    snap->level = s_level;
    snap->low = s_low;
    snap->critical = s_critical;
    snap->raw_status = s_raw_status;
    snap->chrg_low = s_chrg_low;
    snap->ip_led_low = s_ip_led_low;
    snap->pg_low = s_pg_low;
    snap->seq = ++s_seq;

    atomic_store_explicit(&s_snap_idx, next, memory_order_release);
}

static void post_power_event(int32_t event_id)
{
    yjc_power_event_t evt = {
        .charge_state = (uint8_t)s_charge,
        .level = s_level,
        .mv = s_mv_est,
    };
    /* 实时任务：不等待；默认事件循环不存在时静默丢弃 */
    (void)esp_event_post(YJC_EVENT_POWER, event_id, &evt, sizeof(evt), 0);
}

static void power_tick(void)
{
    charge_path_tick();

    bool level_changed = false;
    bool low_edge = false;
    bool critical_edge = false;
    if ((s_tick & 1u) == 0u) {
        battery_tick(&level_changed, &low_edge, &critical_edge);
    }
    s_tick++;

    /* 有效充电态：充电路径 FAST/SLOW 优先；否则满电标志覆盖 NONE/FAULT */
    yjc_charge_state_t eff = s_path;
    if (s_full && s_path != YJC_CHARGE_FAST && s_path != YJC_CHARGE_SLOW) {
        eff = YJC_CHARGE_FULL;
    }
    bool charge_changed = (eff != s_charge);
    if (charge_changed) {
        s_charge = eff;
    }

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
    s_chrg_low = false;
    s_ip_led_low = false;
    s_pg_low = false;
    s_path = YJC_CHARGE_NONE;
    s_cand = YJC_CHARGE_NONE;
    s_cand_n = 0;
    s_led_last = false;
    s_led_stable_ms = POWER_LED_STABLE_MS;
    s_led_seen = false;
    memset(s_med_buf, 0, sizeof(s_med_buf));
    s_med_pos = 0;
    s_med_n = 0;
    s_ema_mv = 0;
    s_ema_seen = false;
    s_mv = 0;
    s_mv_est = 0;
    s_rest_mv = 0;
    s_fast_base_mv = 0;
    s_raw_path = YJC_CHARGE_NONE;
    s_full = false;
    s_full_hold_ms = 0;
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
