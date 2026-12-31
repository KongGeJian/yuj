#include "board.h"
#include "esp_app_desc.h"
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
#include "hal_motor.h"
#include "hal_radio.h"
#include "svc_link.h"
#include "svc_led.h"
#include "cli.h"

static const char *TAG = "yjc";

static void app_init_services(void)
{
    /* 服务初始化顺序：输入（拥有 I2C0/1 HAL）→ 模型 → 电源（复用 I2C1）→ 反馈。
     * 非射频 HAL 失败降级继续（system-design §4），故障由设备检查页/故障日志呈现。 */
    esp_err_t err = yjc_input_service_init(); /* 拥有 I2C0/I2C1 HAL（ADS7828/TCA9555），UI 背光与后续服务依赖 */
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "input init failed: %s", esp_err_to_name(err));
    }

    /* 尽早点亮 splash logo：显示/LVGL 初始化后立即上屏，其余服务在后台继续加载 */
    esp_err_t ui_err = yjc_ui_init();
    if (ui_err != ESP_OK) {
        ESP_LOGE(TAG, "ui init failed");
    }
    yjc_cli_set_ui_ready(ui_err == ESP_OK);

    ESP_ERROR_CHECK(yjc_model_init());
    err = yjc_power_service_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "power init failed: %s", esp_err_to_name(err));
    }
    err = yjc_feedback_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "feedback init failed: %s", esp_err_to_name(err));
    }
    err = yjc_led_service_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "led init failed: %s", esp_err_to_name(err));
    }
}

static void app_start_services(void)
{
    if (yjc_input_service_start() != ESP_OK) {
        ESP_LOGE(TAG, "input start failed");
    }
    if (yjc_power_service_start() != ESP_OK) {
        ESP_LOGE(TAG, "power start failed");
    }
    if (yjc_feedback_start() != ESP_OK) {
        ESP_LOGE(TAG, "feedback start failed");
    }
    if (yjc_led_service_start() != ESP_OK) {
        ESP_LOGE(TAG, "led start failed");
    }
}

static void app_start_link(void)
{
    /* 链路：按当前协议启动主站；射频失败降级继续 */
    esp_err_t err = yjc_radio_init();
    if (err == ESP_OK) {
        err = yjc_link_init();
        if (err == ESP_OK) {
            err = yjc_link_start();
        }
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "link init/start failed: %s", esp_err_to_name(err));
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "======== yuj-core boot ========");
    /* 最早拉低马达脚：GPIO40 复位默认是 JTAG MTDO（USB 连接时复位窗口可能被驱动），
     * 先配成 LEDC 0 占空比，避免 monitor/Ctrl+R 复位期间马达误转（PCB 改版建议换非 JTAG 脚）。 */
    esp_err_t motor_err = yjc_motor_init();
    if (motor_err != ESP_OK) {
        ESP_LOGE(TAG, "motor early init failed: %s", esp_err_to_name(motor_err));
    }

    const esp_app_desc_t *desc = esp_app_get_description();
    esp_chip_info_t chip = {0};
    esp_chip_info(&chip);
    ESP_LOGI(TAG, "ver: %s (build %s %s) | chip: %d core(s), rev %d", desc->version, desc->date, desc->time, chip.cores,
             chip.revision);

    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(yjc_storage_init());
    ESP_ERROR_CHECK(yjc_storage_ensure_schema());
    ESP_ERROR_CHECK(yjc_board_init());

    app_init_services();
    app_start_services();
    app_start_link();

    /* 开机不自动绑定：绑定由模型设置→绑定页手动发起；未绑定时不建链/不发射，LED 蓝慢呼吸。 */

    /* 服务就绪 → 建页面体系；splash 保持 max(2s, 页面就绪) 后移除 */
    if (yjc_ui_pages_start() != ESP_OK) {
        ESP_LOGE(TAG, "ui pages start failed");
    }

    ESP_LOGI(TAG, "======== yuj-core ready ========");

    /* 服务与页面就绪后再启动 CLI，避免提示符与启动日志交错。
     * 常规运行不刷周期性遥测日志：状态看 UI，异常看启动/错误日志，兜底用串口 CLI。 */
    yjc_cli_start();
    vTaskDelete(NULL);
}
