#include <inttypes.h>

#include "board.h"
#include "demo.h"
#include "esp_chip_info.h"
#include "esp_idf_version.h"
#include "esp_log.h"
#include "svc_storage.h"

static const char *TAG = "core";

void app_main(void)
{
    ESP_LOGI(TAG, "yuj-core boot, IDF %d.%d.%d", ESP_IDF_VERSION_MAJOR, ESP_IDF_VERSION_MINOR, ESP_IDF_VERSION_PATCH);

    esp_chip_info_t chip = {0};
    esp_chip_info(&chip);
    ESP_LOGI(TAG, "chip: %d core(s), rev %d", chip.cores, chip.revision);

    ESP_ERROR_CHECK(core_storage_init());
    ESP_ERROR_CHECK(core_board_init());

    /* bring-up：逐个初始化并验证各模块；正式任务骨架（链路 4ms > 输入 > UI）留待后续段 */
    core_demo_run();
}
