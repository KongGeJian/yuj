#include "svc_link.h"

#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal_input.h"
#include "hal_radio.h"
#include "yj_fhss.h"
#include "yj_link.h"
#include "yj_lq.h"
#include "yj_protocol.h"

static const char *TAG = "svc_link";

static yjc_link_status_t s_status;
static portMUX_TYPE s_status_mux = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t s_task;
static yj_lq_t s_lq;
/* 最近一次有效心跳时刻（仅链路任务写，up 判定经 status 快照发布） */
static int64_t last_hb_us;

/* ADS7828 原始码（12bit，外部 3.3V 基准）→ 协议通道值 -1000..+1000。 */
static int16_t adc_to_ch(uint16_t raw)
{
    int32_t v = ((int32_t)raw - 2048) * 1000 / 2048;
    if (v > YJ_CH_RAW_MAX) {
        v = YJ_CH_RAW_MAX;
    }
    if (v < YJ_CH_RAW_MIN) {
        v = YJ_CH_RAW_MIN;
    }
    return (int16_t)v;
}

static void link_task(void *arg)
{
    (void)arg;
    /* 初值取中位：输入故障时首帧即为中性，不会把 0 当满舵发出去 */
    uint16_t adc[INPUT_ADC_CHANNELS] = {2048, 2048, 2048, 2048, 2048, 2048, 2048, 2048};
    yjc_link_status_t st = {0};
    uint8_t hop = 0;
    TickType_t next = xTaskGetTickCount();

    for (;;) {
        vTaskDelayUntil(&next, pdMS_TO_TICKS(4));

        /* P3 取舍：ADS7828 在链路任务内直读（0.8ms 预算内）；正式骨架归 svc_input 自持节拍。
         * 用静默快速读取：1ms/事务（input_read_all_fast）、失败不打日志，避免实时任务被 I2C 故障拖慢/刷屏。 */
        esp_err_t in_err = input_read_all_fast(adc);

        yj_ctrl_frame_t f;
        memset(&f, 0, sizeof(f));
        f.type = YJ_TYPE_CTRL;
        f.hop = hop;
        if (in_err != ESP_OK) {
            /* 输入不可用：沿用上一帧通道值，置 STALE 提示接收机。
             * 本拍仅置位，消费方在 P5 failsafe/后续处理。 */
            f.flags |= YJ_CTRL_INPUT_STALE;
        }
        for (unsigned i = 0; i < 8u && i < YJ_CH_COUNT; i++) {
            f.ch[i] = adc_to_ch(adc[i]);
        }

        uint8_t frame[YJ_CTRL_MIN_LEN];
        if (yj_ctrl_encode(frame, sizeof(frame), &f) == YJ_CTRL_MIN_LEN) {
            uint8_t ch = yj_hop_channel(YJ_LINK_SEED_DEFAULT, hop);
            if (radio_set_channel(ch) == ESP_OK) {
                st.channel = ch;
            } else {
                st.tx_fail++;
            }
            if (radio_tx(frame, sizeof(frame)) == ESP_OK) {
                st.tx++;
            } else {
                st.tx_fail++;
            }
        }

        uint8_t hb_buf[YJ_LINK_HB_WIDTH];
        uint8_t got = 0;
        if (radio_rx(hb_buf, sizeof(hb_buf), 1200, &got) == ESP_OK) {
            yj_hb_frame_t hb;
            if (yj_hb_decode(hb_buf, got, &hb)) {
                st.rx++;
                st.lq_up = hb.lq_up;
                st.batt_cv = hb.batt_cv;
                if (hb.hop_echo != hop) {
                    /* 诊断计数：单主站下 rx 回传帧内 hop，条件恒假，echo_mismatch 应恒 0；
                     * hop = hb.hop_echo 只是防御性回退。失步自愈由 rx 扫频完成，
                     * 这里不声称能校正跳频。 */
                    hop = hb.hop_echo;
                    st.echo_mismatch++;
                }
                yj_lq_add(&s_lq, true);
                last_hb_us = esp_timer_get_time();
            } else {
                yj_lq_add(&s_lq, false);
            }
        } else {
            yj_lq_add(&s_lq, false);
        }
        /* 1s 内收到过有效心跳才算链路 up */
        st.up = (last_hb_us != 0) && (esp_timer_get_time() - last_hb_us < 1000000);
        st.lq_down = yj_lq_pct(&s_lq);
        st.hop = hop;
        hop++;

        /* 快照一次性写入，读端临界区拷贝，避免撕裂 */
        portENTER_CRITICAL(&s_status_mux);
        s_status = st;
        portEXIT_CRITICAL(&s_status_mux);
    }
}

esp_err_t yjc_link_init(void)
{
    static const uint8_t addr[5] = YJ_LINK_ADDR;
    yj_lq_reset(&s_lq);
    portENTER_CRITICAL(&s_status_mux);
    memset(&s_status, 0, sizeof(s_status));
    portEXIT_CRITICAL(&s_status_mux);
    return radio_config(addr, YJ_LINK_CH_DEFAULT, YJ_LINK_HB_WIDTH);
}

esp_err_t yjc_link_start(void)
{
    if (s_task != NULL) {
        return ESP_OK;
    }
    if (xTaskCreatePinnedToCore(link_task, "svc_link", 4096, NULL, 21, &s_task, 1) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "link task started (4ms, ch=%d)", YJ_LINK_CH_DEFAULT);
    return ESP_OK;
}

esp_err_t yjc_link_status(yjc_link_status_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    portENTER_CRITICAL(&s_status_mux);
    *out = s_status;
    portEXIT_CRITICAL(&s_status_mux);
    return ESP_OK;
}
