#include <inttypes.h>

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
#include "selftest.h"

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
    /* 最早拉低马达脚：GPIO40 复位默认是 JTAG MTDO（USB 连接时复位窗口可能被驱动），
     * 先配成 LEDC 0 占空比，避免 monitor/Ctrl+R 复位期间马达误转（PCB 改版建议换非 JTAG 脚）。 */
    esp_err_t motor_err = yjc_motor_init();
    if (motor_err != ESP_OK) {
        ESP_LOGE(TAG, "motor early init failed: %s", esp_err_to_name(motor_err));
    }

    const esp_app_desc_t *desc = esp_app_get_description();
    ESP_LOGI(TAG, "yuj-core %s boot (built %s %s), IDF %s", desc->version, desc->date, desc->time,
             esp_get_idf_version());

    esp_chip_info_t chip = {0};
    esp_chip_info(&chip);
    ESP_LOGI(TAG, "chip: %d core(s), rev %d", chip.cores, chip.revision);

#if CONFIG_YJC_SELFTEST
    /* 硬件自检模式：跳过服务/UI/链路，逐项 PASS/FAIL 后进入循环监控 */
    ESP_LOGW(TAG, "SELF-TEST mode");
    ESP_ERROR_CHECK(yjc_storage_init());
    ESP_ERROR_CHECK(yjc_board_init());
    yjc_selftest_run();
#endif

    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(yjc_storage_init());
    ESP_ERROR_CHECK(yjc_storage_ensure_schema());
    ESP_ERROR_CHECK(yjc_board_init());

    /* 服务初始化顺序：输入（拥有 I2C0/1 HAL）→ 模型 → 电源（复用 I2C1）→ 反馈。
     * 非射频 HAL 失败降级继续（system-design §4），故障由监控行/后续系统信息页呈现。 */
    esp_err_t err;
    err = yjc_input_service_init(); /* 拥有 I2C0/I2C1 HAL（ADS7828/TCA9555），UI 背光与后续服务依赖 */
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "input init failed: %s", esp_err_to_name(err));
    }

    /* 尽早点亮 splash logo：显示/LVGL 初始化后立即上屏，其余服务在后台继续加载 */
    if (yjc_ui_init() != ESP_OK) {
        ESP_LOGE(TAG, "ui init failed");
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
    err = yjc_led_service_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "led init failed: %s", esp_err_to_name(err));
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
    if (yjc_led_service_start() != ESP_OK) {
        ESP_LOGE(TAG, "led start failed");
    }

    /* 链路占位（C3）：按当前协议(v2)启动主站；射频失败降级（joint 阶段再完善） */
    err = yjc_radio_init();
    if (err == ESP_OK) {
        err = yjc_link_init();
        if (err == ESP_OK) {
            err = yjc_link_start();
        }
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "link init/start failed: %s", esp_err_to_name(err));
    }

    /* 服务就绪 → 建页面体系；splash 保持 max(2s, 页面就绪) 后移除 */
    if (yjc_ui_pages_start() != ESP_OK) {
        ESP_LOGE(TAG, "ui pages start failed");
    }

    /* 再打一次版本行：USB-Serial-JTAG 复位重枚举时 monitor 会漏掉启动早期日志 */
    ESP_LOGI(TAG, "yuj-core %s ready", desc->version);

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
            ESP_LOGI(TAG, "in seq=%" PRIu32 " LS=%d/%d RS=%d/%d KNOB=%d/%d sw=%d%d%d%d LB=%d%d RB=%d%d keys=0x%04X %s",
                     in.seq, in.axes[YJC_AXIS_LX], in.axes[YJC_AXIS_LY], in.axes[YJC_AXIS_RX], in.axes[YJC_AXIS_RY],
                     in.axes[YJC_AXIS_KNOB_L], in.axes[YJC_AXIS_KNOB_R], in.switches[0], in.switches[1], in.switches[2],
                     in.switches[3], in.keys[YJC_KEY_L1_ID].down ? 1 : 0, in.keys[YJC_KEY_L2_ID].down ? 1 : 0,
                     in.keys[YJC_KEY_R2_ID].down ? 1 : 0, in.keys[YJC_KEY_R1_ID].down ? 1 : 0, keys_bitmap(&in),
                     yjc_input_healthy() ? "ok" : "FAULT");
        }
        if (pw_ok) {
            ESP_LOGI(TAG, "pwr chg=%d mv=%u lvl=%u low=%d crit=%d p1=0x%02X", (int)pw.charge, pw.mv, pw.level, pw.low,
                     pw.critical, pw.raw_status);
        }
        if (ch_ok) {
            ESP_LOGI(TAG, "ch us: %u %u %u %u %u %u %u %u %u %u %u %u", ch[0], ch[1], ch[2], ch[3], ch[4], ch[5], ch[6],
                     ch[7], ch[8], ch[9], ch[10], ch[11]);
        }
        yjc_link_status_t lk;
        if (yjc_link_status(&lk) == ESP_OK) {
            ESP_LOGI(TAG, "link tx=%lu tx_fail=%lu rx=%lu hop=%u ch=%u lq %u/%u up=%d", (unsigned long)lk.tx,
                     (unsigned long)lk.tx_fail, (unsigned long)lk.rx, lk.hop, lk.channel, lk.lq_down, lk.lq_up, lk.up);
        }
        tick++;
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
