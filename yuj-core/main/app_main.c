#include <inttypes.h>

#include "board.h"
#include "esp_chip_info.h"
#include "esp_idf_version.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal_input.h"
#include "hal_radio.h"
#include "svc_link.h"
#include "svc_storage.h"

static const char *TAG = "yjc";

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
