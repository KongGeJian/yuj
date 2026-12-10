#include <inttypes.h>

#include "board.h"
#include "esp_chip_info.h"
#include "esp_idf_version.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal_input.h"
#include "hal_radio.h"
#include "svc_link.h"
#include "svc_storage.h"

static const char *TAG = "yjc";
static esp_timer_handle_t s_bind_retry;

/* 自动绑定超时后重试：每 10s 检查一次，成功落盘或已有记录即停 */
static void bind_retry_cb(void *arg)
{
    (void)arg;
    yjc_link_status_t st;
    if (yjc_link_status(&st) != ESP_OK) {
        return;
    }
    if (st.bind_valid || st.bind_stored) {
        (void)esp_timer_stop(s_bind_retry);
        return;
    }
    /* 未绑定但链路可用时不打断（出厂默认两端可通信），仅在链路不可用时重试 */
    if (!st.bind_valid && !st.bind_stored && st.bind == YJC_LINK_BIND_TIMEOUT && !st.up) {
        ESP_LOGI(TAG, "auto bind retry (hold PB11 on rx)");
        (void)yjc_link_bind_start();
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "yuj-core boot, IDF %d.%d.%d", ESP_IDF_VERSION_MAJOR, ESP_IDF_VERSION_MINOR, ESP_IDF_VERSION_PATCH);

    esp_chip_info_t chip = {0};
    esp_chip_info(&chip);
    ESP_LOGI(TAG, "chip: %d core(s), rev %d", chip.cores, chip.revision);

    ESP_ERROR_CHECK(yjc_storage_init());
    ESP_ERROR_CHECK(yjc_board_init());

    /* 链路主站：输入采样 → 控制帧 TX → 心跳 RX 窗口（4ms 节拍） */
    ESP_ERROR_CHECK(yjc_input_init());
    ESP_ERROR_CHECK(yjc_radio_init());
    ESP_ERROR_CHECK(yjc_link_init());
    ESP_ERROR_CHECK(yjc_link_start());

    /* P5 过渡入口：仅 NVS 无绑定记录时自动绑定（正式入口在 UI 菜单）；
     * rx 需按住 PB11 进入绑定。bind_valid 为本次上电态（绑定成功但未落盘也为 true），
     * 不能用作判据，否则保存失败会每次上电盲目重绑。 */
    yjc_link_status_t st;
    ESP_ERROR_CHECK(yjc_link_status(&st));
    if (!st.bind_valid && !st.bind_stored) {
        ESP_LOGI(TAG, "no stored binding record, auto bind (hold PB11 on rx)");
        ESP_ERROR_CHECK(yjc_link_bind_start());
        const esp_timer_create_args_t args = {
            .callback = bind_retry_cb,
            .name = "bind_retry",
        };
        ESP_ERROR_CHECK(esp_timer_create(&args, &s_bind_retry));
        ESP_ERROR_CHECK(esp_timer_start_periodic(s_bind_retry, 10 * 1000 * 1000));
    } else if (!st.bind_stored) {
        ESP_LOGW(TAG, "binding valid only for this boot (NVS save failed), auto bind skipped");
    }

    for (;;) {
        ESP_ERROR_CHECK(yjc_link_status(&st));
        ESP_LOGI(TAG, "link tx=%lu tx_fail=%lu rx=%lu hop=%u ch=%u echo_mismatch=%lu lq_down=%u lq_up=%u batt=%u.%02uV link=%d bind=%u valid=%d stored=%d",
                 (unsigned long)st.tx, (unsigned long)st.tx_fail, (unsigned long)st.rx, st.hop, st.channel,
                 (unsigned long)st.echo_mismatch, st.lq_down, st.lq_up, st.batt_cv / 100, st.batt_cv % 100, st.up,
                 st.bind, st.bind_valid, st.bind_stored);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
