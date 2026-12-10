#include <inttypes.h>

#include "board.h"
#include "esp_chip_info.h"
#include "esp_event.h"
#include "esp_idf_version.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "svc_feedback.h"
#include "svc_input.h"
#include "svc_model.h"
#include "svc_power.h"
#include "svc_storage.h"
#include "app_ui.h"

static const char *TAG = "yjc";

static uint16_t keys_bitmap(const yjc_input_snapshot_t *in)
{
    uint16_t bits = 0;
    for (uint8_t i = 0; i < YJC_KEY_COUNT; i++) {
        if (in->keys[i].down) {
            bits |= (uint16_t)(1u << i);
        }
    }
    return bits;
}

void app_main(void)
{
    ESP_LOGI(TAG, "yuj-core boot, IDF %d.%d.%d", ESP_IDF_VERSION_MAJOR, ESP_IDF_VERSION_MINOR, ESP_IDF_VERSION_PATCH);

    esp_chip_info_t chip = {0};
    esp_chip_info(&chip);
    ESP_LOGI(TAG, "chip: %d core(s), rev %d", chip.cores, chip.revision);

    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(yjc_storage_init());
    ESP_ERROR_CHECK(yjc_storage_ensure_schema());
    ESP_ERROR_CHECK(yjc_board_init());

    /* 服务初始化顺序：输入（拥有 I2C0/1 HAL）→ 模型 → 电源（复用 I2C1）→ 反馈。
     * 非射频 HAL 失败降级继续（system-design §4），故障由监控行/后续系统信息页呈现。 */
    esp_err_t err;
    err = yjc_input_service_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "input init failed: %s", esp_err_to_name(err));
    }
    ESP_ERROR_CHECK(yjc_model_init());
    err = yjc_power_service_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "power init failed: %s", esp_err_to_name(err));
    }
    err = yjc_feedback_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "feedback init failed: %s", esp_err_to_name(err));
    }

    if (yjc_input_service_start() != ESP_OK) {
        ESP_LOGE(TAG, "input start failed");
    }
    if (yjc_power_service_start() != ESP_OK) {
        ESP_LOGE(TAG, "power start failed");
    }
    if (yjc_feedback_start() != ESP_OK) {
        ESP_LOGE(TAG, "feedback start failed");
    }

    /* UI（C2）：LVGL 端口 + splash；失败降级继续（串口仍可验证服务层） */
    if (yjc_ui_init() != ESP_OK) {
        ESP_LOGE(TAG, "ui init failed");
    }

    /* 链路主站（C3）后续接入；此处 1Hz 串口监控验证服务层 */
    uint32_t tick = 0;
    for (;;) {
        yjc_input_snapshot_t in;
        yjc_power_snapshot_t pw;
        uint16_t ch[YJC_MODEL_CHANNELS] = {0};
        bool in_ok = yjc_input_snapshot(&in);
        bool pw_ok = yjc_power_snapshot(&pw);
        bool ch_ok = yjc_model_apply_channels(ch);

        if (in_ok) {
            ESP_LOGI(TAG,
                     "in seq=%" PRIu32 " ax=%d/%d/%d/%d/%d/%d sw=%d%d%d%d keys=0x%04X %s",
                     in.seq, in.axes[0], in.axes[1], in.axes[2], in.axes[3], in.axes[4], in.axes[5],
                     in.switches[0], in.switches[1], in.switches[2], in.switches[3], keys_bitmap(&in),
                     yjc_input_healthy() ? "ok" : "FAULT");
        }
        if (pw_ok) {
            ESP_LOGI(TAG, "pwr chg=%d mv=%u lvl=%u low=%d crit=%d", (int)pw.charge, pw.mv, pw.level, pw.low,
                     pw.critical);
        }
        if (ch_ok) {
            ESP_LOGI(TAG, "ch us: %u %u %u %u %u %u %u %u %u %u %u %u", ch[0], ch[1], ch[2], ch[3], ch[4], ch[5],
                     ch[6], ch[7], ch[8], ch[9], ch[10], ch[11]);
        }
        tick++;
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
