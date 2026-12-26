#include "svc_led.h"

#include <stdatomic.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal_led.h"
#include "led_logic.h"
#include "nvs.h"
#include "svc_input.h"
#include "svc_link.h"
#include "svc_power.h"
#include "svc_storage.h"

static const char *TAG = "svc_led";

#define LED_TASK_NAME  "svc_led"
#define LED_TASK_PRIO  2 /* 低于 feedback(3)，只做状态灯/Logo 背光 */
#define LED_TASK_STACK 3072
#define LED_TASK_CORE  0
#define LED_PERIOD_MS  50

#define LED_CFG_EN    (1u << 0)
#define LED_CFG_BRI_S 1u
#define LED_CFG_BRI_M (3u << LED_CFG_BRI_S)

static atomic_uint s_cfg;
static atomic_bool s_test_active;
static atomic_uint s_test_rgb;
static TaskHandle_t s_task;
static bool s_inited;

static uint32_t cfg_pack(bool enabled, yjc_led_brightness_t bri)
{
    return (enabled ? LED_CFG_EN : 0u) | (((uint32_t)bri & 3u) << LED_CFG_BRI_S);
}

static void led_task(void *arg)
{
    (void)arg;
    TickType_t next = xTaskGetTickCount();
    bool have_last = false;
    uint8_t last_r = 0, last_g = 0, last_b = 0;

    for (;;) {
        yjc_power_snapshot_t pw = {0};
        yjc_link_status_t lk = {0};
        bool pw_ok = yjc_power_snapshot(&pw);
        (void)yjc_link_status(&lk);

        yjc_led_inputs_t in = {
            .input_healthy = yjc_input_healthy(),
            .battery_low = pw_ok && pw.low,
            .battery_critical = pw_ok && pw.critical,
            .link_up = lk.up,
            .binding = lk.bind == YJC_LINK_BIND_RUNNING && !lk.bind_pause,
        };
        yjc_led_state_t state = yjc_led_resolve_state(&in);
        uint32_t cfg = atomic_load_explicit(&s_cfg, memory_order_relaxed);
        bool enabled = (cfg & LED_CFG_EN) != 0u;
        yjc_led_brightness_t bri = (yjc_led_brightness_t)((cfg & LED_CFG_BRI_M) >> LED_CFG_BRI_S);
        uint32_t elapsed_ms = (uint32_t)(esp_timer_get_time() / 1000);

        uint32_t rgb = yjc_led_effect_rgb(state, bri, elapsed_ms, enabled);
        if (atomic_load_explicit(&s_test_active, memory_order_relaxed)) {
            rgb = atomic_load_explicit(&s_test_rgb, memory_order_relaxed) & 0xFFFFFFu;
        }
        uint8_t r = (uint8_t)((rgb >> 16) & 0xFFu);
        uint8_t g = (uint8_t)((rgb >> 8) & 0xFFu);
        uint8_t b = (uint8_t)(rgb & 0xFFu);

        if (!have_last || r != last_r || g != last_g || b != last_b) {
            if (r == 0u && g == 0u && b == 0u) {
                (void)led_off();
            } else {
                (void)led_set_rgb(r, g, b);
            }
            last_r = r;
            last_g = g;
            last_b = b;
            have_last = true;
        }
        vTaskDelayUntil(&next, pdMS_TO_TICKS(LED_PERIOD_MS));
    }
}

esp_err_t yjc_led_service_init(void)
{
    if (s_inited) {
        return ESP_OK;
    }
    esp_err_t err = yjc_led_init();
    if (err != ESP_OK) {
        return err;
    }

    bool enabled = true;
    yjc_led_brightness_t bri = YJC_LED_BRI_MID;
    nvs_handle_t h;
    if (nvs_open(YJC_NVS_CFG, NVS_READONLY, &h) == ESP_OK) {
        uint8_t v = 0;
        if (nvs_get_u8(h, YJC_NVS_KEY_LED_ON, &v) == ESP_OK) {
            enabled = v != 0u;
        }
        if (nvs_get_u8(h, YJC_NVS_KEY_LED_BRI, &v) == ESP_OK && v < YJC_LED_BRI_COUNT) {
            bri = (yjc_led_brightness_t)v;
        }
        nvs_close(h);
    }
    atomic_store(&s_cfg, cfg_pack(enabled, bri));
    atomic_store(&s_test_active, false);
    atomic_store(&s_test_rgb, 0u);
    s_inited = true;
    ESP_LOGI(TAG, "status LED ready (on=%d bri=%u)", enabled ? 1 : 0, (unsigned)bri);
    return ESP_OK;
}

esp_err_t yjc_led_service_start(void)
{
    if (s_task != NULL) {
        return ESP_OK;
    }
    if (!s_inited) {
        return ESP_ERR_INVALID_STATE;
    }
    if (xTaskCreatePinnedToCore(led_task, LED_TASK_NAME, LED_TASK_STACK, NULL, LED_TASK_PRIO, &s_task, LED_TASK_CORE) !=
        pdPASS) {
        s_task = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void yjc_led_set_enabled(bool enabled)
{
    uint32_t cfg = atomic_load_explicit(&s_cfg, memory_order_relaxed);
    if (enabled) {
        cfg |= LED_CFG_EN;
    } else {
        cfg &= ~LED_CFG_EN;
    }
    atomic_store_explicit(&s_cfg, cfg, memory_order_relaxed);
}

void yjc_led_set_brightness(yjc_led_brightness_t bri)
{
    if ((unsigned)bri >= YJC_LED_BRI_COUNT) {
        return;
    }
    uint32_t cfg = atomic_load_explicit(&s_cfg, memory_order_relaxed);
    cfg = (cfg & ~LED_CFG_BRI_M) | (((uint32_t)bri & 3u) << LED_CFG_BRI_S);
    atomic_store_explicit(&s_cfg, cfg, memory_order_relaxed);
}

void yjc_led_set_test_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    atomic_store_explicit(&s_test_rgb, ((uint32_t)r << 16) | ((uint32_t)g << 8) | b, memory_order_relaxed);
    atomic_store_explicit(&s_test_active, true, memory_order_relaxed);
}

void yjc_led_clear_test(void)
{
    atomic_store_explicit(&s_test_active, false, memory_order_relaxed);
}
