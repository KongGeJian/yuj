#include "svc_power.h"

#include <stdatomic.h>
#include <stddef.h>
#include <string.h>

#include "board.h"
#include "esp_event.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal_io.h"
#include "hal_power.h"
#include "yjc_events.h"

ESP_EVENT_DEFINE_BASE(YJC_EVENT_POWER);

#define POWER_TASK_NAME "svc_power"
#define POWER_TASK_PRIO 4
#define POWER_TASK_STACK 3072
#define POWER_TASK_CORE 0
#define POWER_PERIOD_MS 50
#define POWER_CONFIRM_SAMPLES 3
#define POWER_BATT_PERIOD_TICKS 2 /* 100ms */
#define POWER_IP_BLINK_WINDOW_US 1500000
#define POWER_IP_BLINK_MIN_TOGGLES 3

#define BATT_MV_FULL 8400
#define BATT_MV_EMPTY 6000
#define BATT_LOW_MV 6400
#define BATT_LOW_CLEAR_MV 6500
#define BATT_CRIT_MV 6100
#define BATT_CRIT_CLEAR_MV 6200

static yjc_power_snapshot_t s_buf[2];
static atomic_uint s_idx;
static uint32_t s_seq;
static bool s_started;

/* 充电状态去抖 */
static yjc_charge_state_t s_chg_stable = YJC_CHARGE_NONE;
static yjc_charge_state_t s_chg_candidate = YJC_CHARGE_NONE;
static uint8_t s_chg_same;

/* IP LED 闪烁检测 */
static bool s_ip_led_last;
static uint32_t s_ip_toggles;
static int64_t s_ip_window_start_us;

/* 电量 */
static uint16_t s_batt_hist[5];
static uint8_t s_batt_hist_n;
static uint8_t s_batt_hist_pos;
static uint16_t s_batt_ema_mv;
static bool s_batt_ema_valid;
static uint8_t s_level_last = 0xFF;
static bool s_low;
static bool s_critical;
static bool s_low_posted;
static bool s_crit_posted;

static uint16_t median5(const uint16_t *v, uint8_t n)
{
    uint16_t t[5];
    memcpy(t, v, sizeof(uint16_t) * n);
    for (uint8_t i = 1; i < n; i++) {
        uint16_t x = t[i];
        int8_t j = (int8_t)i - 1;
        while (j >= 0 && t[j] > x) {
            t[j + 1] = t[j];
            j--;
        }
        t[j + 1] = x;
    }
    return t[n / 2u];
}

static yjc_charge_state_t decode_charge(uint8_t bits, bool *ip_low)
{
    bool chrg_low = ((bits >> BOARD_TCA2_P1_TP5100_CHRG) & 1u) == 0;
    bool ip = ((bits >> BOARD_TCA2_P1_IP2326_LED) & 1u) == 0;
    bool stdby_low = ((bits >> BOARD_TCA2_P1_TP5100_STDBY) & 1u) == 0;
    *ip_low = ip;

    if (chrg_low) {
        return YJC_CHARGE_FAST;
    }
    if (ip) {
        return YJC_CHARGE_SLOW;
    }
    if (stdby_low) {
        return YJC_CHARGE_FULL;
    }
    return YJC_CHARGE_NONE;
}

static void publish(const yjc_power_snapshot_t *snap)
{
    unsigned cur = atomic_load_explicit(&s_idx, memory_order_relaxed);
    unsigned next = cur ^ 1u;
    s_seq++;
    s_buf[next] = *snap;
    s_buf[next].seq = s_seq;
    atomic_store_explicit(&s_idx, next, memory_order_release);
}

static void post_event(yjc_power_event_id_t id, const yjc_power_snapshot_t *snap)
{
    yjc_power_event_t ev = {
        .charge_state = (uint8_t)snap->charge,
        .level = snap->level,
        .mv = snap->mv,
    };
    (void)esp_event_post(YJC_EVENT_POWER, (int32_t)id, &ev, sizeof(ev), 0);
}

/* 返回 true 表示充电态发生变化 */
static bool charge_tick(void)
{
    uint8_t bits = 0;
    if (io_read_charge_status(&bits) != ESP_OK) {
        return false; /* 保持上一状态，不误报 */
    }

    bool ip_low = false;
    yjc_charge_state_t raw = decode_charge(bits, &ip_low);

    int64_t now_us = esp_timer_get_time();
    if (s_ip_window_start_us == 0) {
        s_ip_window_start_us = now_us;
        s_ip_led_last = ip_low;
    } else if (ip_low != s_ip_led_last) {
        s_ip_led_last = ip_low;
        s_ip_toggles++;
    }
    if ((now_us - s_ip_window_start_us) >= POWER_IP_BLINK_WINDOW_US) {
        if (s_ip_toggles >= POWER_IP_BLINK_MIN_TOGGLES) {
            raw = YJC_CHARGE_FAULT;
            s_chg_candidate = raw;
            s_chg_same = POWER_CONFIRM_SAMPLES;
        }
        s_ip_window_start_us = now_us;
        s_ip_toggles = 0;
    }

    if (raw == YJC_CHARGE_FAULT) {
        /* 已在上面直通 */
    } else if (raw == s_chg_candidate) {
        if (s_chg_same < POWER_CONFIRM_SAMPLES) {
            s_chg_same++;
        }
    } else {
        s_chg_candidate = raw;
        s_chg_same = 1;
    }

    if (s_chg_same >= POWER_CONFIRM_SAMPLES && s_chg_stable != s_chg_candidate) {
        s_chg_stable = s_chg_candidate;
        return true;
    }
    return false;
}

static void battery_tick(yjc_power_snapshot_t *snap)
{
    int mv = 0;
    if (power_read_battery_mv(&mv) != ESP_OK || mv <= 0) {
        return;
    }
    if (mv > BATT_MV_FULL) {
        mv = BATT_MV_FULL;
    }
    s_batt_hist[s_batt_hist_pos] = (uint16_t)mv;
    s_batt_hist_pos = (uint8_t)((s_batt_hist_pos + 1u) % 5u);
    if (s_batt_hist_n < 5u) {
        s_batt_hist_n++;
    }
    uint16_t med = median5(s_batt_hist, s_batt_hist_n);
    if (!s_batt_ema_valid) {
        s_batt_ema_mv = med;
        s_batt_ema_valid = true;
    } else {
        s_batt_ema_mv = (uint16_t)((3u * s_batt_ema_mv + med) / 4u);
    }
    snap->mv = s_batt_ema_mv;

    int32_t lv = ((int32_t)s_batt_ema_mv - BATT_MV_EMPTY) * 100 / (BATT_MV_FULL - BATT_MV_EMPTY);
    if (lv < 0) {
        lv = 0;
    }
    if (lv > 100) {
        lv = 100;
    }
    snap->level = (uint8_t)lv;

    if (!s_low && s_batt_ema_mv <= BATT_LOW_MV) {
        s_low = true;
    } else if (s_low && s_batt_ema_mv > BATT_LOW_CLEAR_MV) {
        s_low = false;
    }
    if (!s_critical && s_batt_ema_mv <= BATT_CRIT_MV) {
        s_critical = true;
    } else if (s_critical && s_batt_ema_mv > BATT_CRIT_CLEAR_MV) {
        s_critical = false;
    }
    snap->low = s_low;
    snap->critical = s_critical;
}

static void power_task(void *arg)
{
    (void)arg;
    TickType_t next = xTaskGetTickCount();
    uint32_t tick = 0;
    for (;;) {
        bool chg_changed = charge_tick();

        yjc_power_snapshot_t snap;
        memset(&snap, 0, sizeof(snap));
        snap.charge = s_chg_stable;
        snap.mv = s_batt_ema_mv;
        snap.level = s_level_last == 0xFF ? 0u : s_level_last;
        snap.low = s_low;
        snap.critical = s_critical;

        if ((tick % POWER_BATT_PERIOD_TICKS) == 0u) {
            battery_tick(&snap);
            if (snap.level != s_level_last) {
                s_level_last = snap.level;
                post_event(YJC_BATT_LEVEL, &snap);
            }
            if (snap.low && !s_low_posted) {
                s_low_posted = true;
                post_event(YJC_BATT_LOW, &snap);
            } else if (!snap.low) {
                s_low_posted = false;
            }
            if (snap.critical && !s_crit_posted) {
                s_crit_posted = true;
                post_event(YJC_BATT_CRITICAL, &snap);
            } else if (!snap.critical) {
                s_crit_posted = false;
            }
        }

        publish(&snap);
        if (chg_changed) {
            post_event(YJC_CHARGE_CHANGED, &snap);
        }

        tick++;
        vTaskDelayUntil(&next, pdMS_TO_TICKS(POWER_PERIOD_MS));
    }
}

esp_err_t yjc_power_service_init(void)
{
    memset(s_buf, 0, sizeof(s_buf));
    s_buf[0].charge = YJC_CHARGE_NONE;
    atomic_store_explicit(&s_idx, 0u, memory_order_relaxed);
    return ESP_OK;
}

esp_err_t yjc_power_service_start(void)
{
    if (s_started) {
        return ESP_OK;
    }
    if (xTaskCreatePinnedToCore(power_task, POWER_TASK_NAME, POWER_TASK_STACK, NULL, POWER_TASK_PRIO, NULL,
                                POWER_TASK_CORE) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    s_started = true;
    return ESP_OK;
}

bool yjc_power_snapshot(yjc_power_snapshot_t *out)
{
    if (out == NULL) {
        return false;
    }
    unsigned cur = atomic_load_explicit(&s_idx, memory_order_acquire);
    memcpy(out, &s_buf[cur], sizeof(*out));
    return true;
}
