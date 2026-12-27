#include "svc_feedback.h"

#include <stddef.h>
#include <string.h>

#include "esp_event.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "hal_audio.h"
#include "hal_motor.h"

#define FEEDBACK_TASK_NAME     "svc_feedback"
#define FEEDBACK_TASK_PRIO     3
#define FEEDBACK_TASK_STACK    3072
#define FEEDBACK_TASK_CORE     0
#define FEEDBACK_QUEUE_LEN     8
#define FEEDBACK_DEDUPE_US     100000
#define FEEDBACK_KEY_DEDUPE_US 150000
#define FEEDBACK_TEST_GAP_MS   80u
#define FEEDBACK_VIB_ON_LEVEL  80

/*
 * 震动片段编码：每项 uint16，高字节 = on_ms / 10，低字节 = off_ms / 10；0 = 结束。
 * 例：0x0A0A = 100ms on + 100ms off；0x1010, 0x1010, 0 = 160ms on/160ms off ×2。
 */
typedef struct {
    const uint16_t *vib;   /* 震动片段，NULL = 无 */
    const uint16_t *tones; /* 音调：freq_hz, dur_ms 成对，0 频率=结束 */
} yjc_fb_pattern_t;

static const uint16_t p_mid[] = {0x0A0A, 0};            /* 100ms on / 100ms off */
static const uint16_t p_long[] = {0x1E1E, 0};           /* 300ms on / 300ms off */
static const uint16_t p_model[] = {0x0C06, 0x0C06, 0};  /* 120ms on / 60ms off ×2 */
static const uint16_t p_double[] = {0x0108, 0x0108, 0}; /* 10ms on / 80ms off ×2 */

static const uint16_t t_menu[] = {1800, 20, 0, 0};
static const uint16_t t_confirm[] = {2400, 30, 0, 0};
static const uint16_t t_back[] = {1200, 25, 0, 0};
static const uint16_t t_key[] = {2000, 20, 0, 0};
static const uint16_t t_low[] = {800, 200, 600, 250, 0, 0};
static const uint16_t t_crit[] = {600, 150, 600, 150, 600, 200, 0, 0};
static const uint16_t t_down[] = {500, 300, 400, 300, 0, 0};
static const uint16_t t_model[] = {1600, 40, 2200, 60, 0, 0};
static const uint16_t t_bind[] = {1800, 40, 2600, 80, 0, 0};
static const uint16_t t_fault[] = {1000, 120, 700, 120, 1000, 120, 0, 0};

/* 按键/低电提示仅声音（低电另由 RGB 状态灯提示）；震动留给模型切换/绑定/断链/充电故障等 */
static const yjc_fb_pattern_t s_patterns[] = {
    [YJC_FB_MENU_MOVE] = {NULL, t_menu},   [YJC_FB_CONFIRM] = {NULL, t_confirm},
    [YJC_FB_BACK] = {NULL, t_back},        [YJC_FB_KEY] = {NULL, t_key},
    [YJC_FB_LOW_BATTERY] = {NULL, t_low},  [YJC_FB_CRITICAL] = {NULL, t_crit},
    [YJC_FB_LINK_DOWN] = {p_long, t_down}, [YJC_FB_MODEL_SWITCH] = {p_model, t_model},
    [YJC_FB_BIND_OK] = {p_mid, t_bind},    [YJC_FB_CHARGE_FAULT] = {p_double, t_fault},
};

typedef struct {
    uint8_t id; /* yjc_feedback_id_t；0xFE=测试音，0xFF=测试马达 */
    uint8_t motor_pct;
    uint16_t tone_hz;
    uint16_t pulse_ms;
    uint8_t count;
} fb_item_t;

#define FB_CMD_TEST_TONE  0xFEu
#define FB_CMD_TEST_MOTOR 0xFFu

static QueueHandle_t s_queue;
static bool s_muted;
static bool s_key_beep = true;
static bool s_started;
static uint8_t s_last_id;
static int64_t s_last_us;
static uint8_t s_last_key_id;
static int64_t s_last_key_us;

static bool is_key_beep_id(yjc_feedback_id_t id)
{
    return id == YJC_FB_MENU_MOVE || id == YJC_FB_CONFIRM || id == YJC_FB_BACK || id == YJC_FB_KEY;
}

static void vibrate(const uint16_t *vib)
{
    if (vib == NULL || s_muted) {
        return;
    }
    for (const uint16_t *seg = vib; *seg != 0u; seg++) {
        uint32_t on_ms = ((*seg >> 8) & 0xFFu) * 10u;
        uint32_t off_ms = (*seg & 0xFFu) * 10u;
        if (on_ms > 0u) {
            (void)motor_pulse_train(FEEDBACK_VIB_ON_LEVEL, on_ms, 0u, 1u);
        }
        /* 段间间隔只在后面还有震动段时生效；段间静默由本任务延时实现，尾段不拖慢后续提示 */
        if (seg[1] != 0u && off_ms > 0u) {
            vTaskDelay(pdMS_TO_TICKS(off_ms));
        }
    }
}

static void tones(const uint16_t *seq)
{
    if (seq != NULL) {
        (void)audio_play_tones(seq);
    }
}

static void feedback_task(void *arg)
{
    (void)arg;
    fb_item_t item = {0};
    for (;;) {
        if (xQueueReceive(s_queue, &item, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (item.id == FB_CMD_TEST_TONE) {
            (void)audio_tone_repeat(item.tone_hz, item.pulse_ms, FEEDBACK_TEST_GAP_MS, item.count);
            continue;
        }
        if (item.id == FB_CMD_TEST_MOTOR) {
            (void)motor_pulse_train(item.motor_pct, item.pulse_ms, FEEDBACK_TEST_GAP_MS, item.count);
            continue;
        }
        if (item.id == 0u || item.id >= sizeof(s_patterns) / sizeof(s_patterns[0])) {
            continue;
        }
        const yjc_fb_pattern_t *p = &s_patterns[item.id];
        vibrate(p->vib);
        tones(p->tones);
    }
}

static void on_power_event(void *arg, esp_event_base_t base, int32_t event_id, void *data)
{
    (void)arg;
    (void)base;
    (void)data;
    if (event_id == YJC_BATT_LOW) {
        (void)yjc_feedback_play(YJC_FB_LOW_BATTERY);
    } else if (event_id == YJC_BATT_CRITICAL) {
        (void)yjc_feedback_play(YJC_FB_CRITICAL);
    } else if (event_id == YJC_CHARGE_CHANGED) {
        /* 充电故障由 UI/后续事件细化；此处不发声 */
    }
}

static void on_link_event(void *arg, esp_event_base_t base, int32_t event_id, void *data)
{
    (void)arg;
    (void)base;
    (void)data;
    if (event_id == YJC_LINK_DOWN) {
        (void)yjc_feedback_play(YJC_FB_LINK_DOWN);
    } else if (event_id == YJC_BIND_OK) {
        (void)yjc_feedback_play(YJC_FB_BIND_OK);
    }
}

static void on_model_event(void *arg, esp_event_base_t base, int32_t event_id, void *data)
{
    (void)arg;
    (void)base;
    (void)data;
    if (event_id == YJC_MODEL_CHANGED) {
        (void)yjc_feedback_play(YJC_FB_MODEL_SWITCH);
    }
}

esp_err_t yjc_feedback_init(void)
{
    s_muted = false;
    s_key_beep = true;
    s_last_id = 0;
    s_last_us = 0;
    s_last_key_id = 0;
    s_last_key_us = 0;
    if (s_queue == NULL) {
        s_queue = xQueueCreate(FEEDBACK_QUEUE_LEN, sizeof(fb_item_t));
        if (s_queue == NULL) {
            return ESP_ERR_NO_MEM;
        }
    }
    esp_err_t err = yjc_motor_init();
    if (err != ESP_OK) {
        return err;
    }
    err = yjc_audio_init();
    if (err != ESP_OK) {
        return err;
    }
    (void)esp_event_handler_register(YJC_EVENT_POWER, ESP_EVENT_ANY_ID, on_power_event, NULL);
    (void)esp_event_handler_register(YJC_EVENT_LINK, ESP_EVENT_ANY_ID, on_link_event, NULL);
    (void)esp_event_handler_register(YJC_EVENT_MODEL, ESP_EVENT_ANY_ID, on_model_event, NULL);
    return ESP_OK;
}

esp_err_t yjc_feedback_start(void)
{
    if (s_started) {
        return ESP_OK;
    }
    if (s_queue == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (xTaskCreatePinnedToCore(feedback_task, FEEDBACK_TASK_NAME, FEEDBACK_TASK_STACK, NULL, FEEDBACK_TASK_PRIO, NULL,
                                FEEDBACK_TASK_CORE) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    s_started = true;
    return ESP_OK;
}

esp_err_t yjc_feedback_play(yjc_feedback_id_t id)
{
    if (s_queue == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!s_key_beep && is_key_beep_id(id)) {
        return ESP_OK;
    }
    int64_t now = esp_timer_get_time();
    if (is_key_beep_id(id)) {
        if (id == s_last_key_id && (now - s_last_key_us) < FEEDBACK_KEY_DEDUPE_US) {
            return ESP_OK;
        }
        s_last_key_id = (uint8_t)id;
        s_last_key_us = now;
    }
    if (id == s_last_id && (now - s_last_us) < FEEDBACK_DEDUPE_US) {
        return ESP_OK;
    }
    s_last_id = (uint8_t)id;
    s_last_us = now;
    fb_item_t item = {.id = (uint8_t)id};
    if (xQueueSend(s_queue, &item, 0) != pdTRUE) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t yjc_feedback_test_tone(uint32_t freq_hz, uint32_t pulse_ms, uint32_t count)
{
    if (s_queue == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (freq_hz == 0u || freq_hz > UINT16_MAX || pulse_ms == 0u || pulse_ms > UINT16_MAX || count == 0u ||
        count > UINT8_MAX) {
        return ESP_ERR_INVALID_ARG;
    }
    fb_item_t item = {
        .id = FB_CMD_TEST_TONE, .tone_hz = (uint16_t)freq_hz, .pulse_ms = (uint16_t)pulse_ms, .count = (uint8_t)count};
    return (xQueueSend(s_queue, &item, 0) == pdTRUE) ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t yjc_feedback_test_motor(uint8_t percent, uint32_t pulse_ms, uint32_t count)
{
    if (s_queue == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (percent > 100u || pulse_ms == 0u || pulse_ms > UINT16_MAX || count == 0u || count > UINT8_MAX) {
        return ESP_ERR_INVALID_ARG;
    }
    fb_item_t item = {
        .id = FB_CMD_TEST_MOTOR, .motor_pct = percent, .pulse_ms = (uint16_t)pulse_ms, .count = (uint8_t)count};
    return (xQueueSend(s_queue, &item, 0) == pdTRUE) ? ESP_OK : ESP_ERR_NO_MEM;
}

void yjc_feedback_set_mute(bool mute)
{
    s_muted = mute;
}

void yjc_feedback_set_key_beep(bool on)
{
    s_key_beep = on;
}
