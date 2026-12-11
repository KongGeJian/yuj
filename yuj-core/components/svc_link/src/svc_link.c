#include "svc_link.h"

#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "svc_input.h"
#include "svc_model.h"
#include "svc_power.h"
#include "hal_radio.h"
#include "nvs.h"
#include "yj_fhss.h"
#include "yj_link.h"
#include "yj_lq.h"
#include "yj_protocol.h"
#include "yjc_events.h"

ESP_EVENT_DEFINE_BASE(YJC_EVENT_LINK);

static const char *TAG = "svc_link";

#define YJC_BIND_NVS_NAMESPACE "yuj_link"
#define YJC_BIND_NVS_KEY       "bind"
#define YJC_BIND_TRIES         50u /* 50×(tx + 50ms rx + 100ms) ≈ 7.5s */
#define YJC_BIND_RX_TIMEOUT_US 50000u
#define YJC_BIND_RETRY_DELAY_MS 100u
/* up 门限 1s + 2s 确认：断链 >2s 后才允许下一次 up 重新下发，单次丢包不重发 */
#define YJC_FAILSAFE_DOWN_RESET_US 2000000

/* NVS 绑定记录（blob 布局即本结构；magic/ver 变更须同步迁移或换 key） */
#define YJC_BIND_MAGIC 0x59425244u
#define YJC_BIND_VER   1u
typedef struct {
    uint32_t magic;
    uint16_t ver;
    uint8_t pad[2];
    uint8_t addr[YJ_LINK_ADDR_LEN];
    uint32_t seed;
} yjc_bind_record_t;

static yjc_link_status_t s_status;
static portMUX_TYPE s_status_mux = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t s_task;
static yj_lq_t s_lq;
/* 最近一次有效心跳时刻（仅链路任务写，up 判定经 status 快照发布） */
static int64_t last_hb_us;

/* 绑定参数：初值为出厂默认，yjc_link_init 用 NVS 有效记录覆盖 */
static yjc_bind_record_t s_bind = {.addr = YJ_LINK_ADDR, .seed = YJ_LINK_SEED_DEFAULT};
static bool s_bind_valid;
/* NVS 中确有绑定 blob（加载成功且长度正确）。bind_valid 还包含“绑定成功但落盘失败”的本次上电态，
 * 自动绑定只认 bind_stored，避免每次上电盲目重绑。 */
static bool s_bind_stored;
static volatile uint8_t s_bind_state = YJC_LINK_BIND_IDLE;

/* failsafe 下发（仅链路任务访问） */
static bool s_failsafe_pending; /* 下一拍用 CFG 帧占位代替控制帧 */
static bool s_failsafe_pushed;  /* 本次 up 已下发过预设 */

/* ADS7828 原始码（12bit，外部 3.3V 基准）→ 协议通道值 -1000..+1000。 */
static void publish_bind(void)
{
    portENTER_CRITICAL(&s_status_mux);
    s_status.bind = s_bind_state;
    s_status.bind_valid = s_bind_valid;
    s_status.bind_stored = s_bind_stored;
    portEXIT_CRITICAL(&s_status_mux);
}

static void bind_load(void)
{
    nvs_handle_t h;
    if (nvs_open(YJC_BIND_NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) {
        s_bind_valid = false;
        s_bind_stored = false;
        return;
    }
    yjc_bind_record_t rec;
    size_t len = sizeof(rec);
    esp_err_t err = nvs_get_blob(h, YJC_BIND_NVS_KEY, &rec, &len);
    nvs_close(h);
    if (err == ESP_OK && len == sizeof(rec) && rec.magic == YJC_BIND_MAGIC &&
        rec.ver == YJC_BIND_VER) {
        s_bind = rec;
        s_bind_valid = true;
        s_bind_stored = true;
    } else {
        /* 无记录、长度/magic/版本不符：回到出厂默认，等待绑定 */
        s_bind_valid = false;
        s_bind_stored = false;
        s_bind = (yjc_bind_record_t){.addr = YJ_LINK_ADDR, .seed = YJ_LINK_SEED_DEFAULT};
    }
}

static esp_err_t bind_save(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(YJC_BIND_NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    yjc_bind_record_t rec = {.magic = YJC_BIND_MAGIC, .ver = YJC_BIND_VER};
    memcpy(rec.addr, s_bind.addr, sizeof(rec.addr));
    rec.seed = s_bind.seed;
    err = nvs_set_blob(h, YJC_BIND_NVS_KEY, &rec, sizeof(rec));
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

/*
 * 绑定循环：在绑定信道用固定地址交换地址/种子。
 * 成功时已把 ACCEPT 参数写入 s_bind（NVS 保存失败仍应用，本次上电可用）。
 * 返回是否收到 ACCEPT；失败原因由 s_bind_state 区分 error/timeout。
 */
static bool bind_cycle(void)
{
    static const uint8_t bind_addr[5] = YJ_LINK_BIND_ADDR;
    yj_bind_frame_t req = {.msg = YJ_BIND_MSG_REQUEST};
    memcpy(req.addr, s_bind.addr, sizeof(req.addr));
    req.seed = esp_random(); /* 每次绑定用新种子，换代后跳频序列不重复 */

    uint8_t out[YJ_BIND_LEN];
    if (yj_bind_encode(out, sizeof(out), &req) != YJ_BIND_LEN ||
        radio_config(bind_addr, YJ_LINK_BIND_CH, YJ_LINK_CTRL_WIDTH) != ESP_OK) {
        s_bind_state = YJC_LINK_BIND_ERROR;
        return false;
    }

    for (unsigned i = 0; i < YJC_BIND_TRIES; i++) {
        (void)radio_tx(out, (uint8_t)sizeof(out));
        uint8_t in[YJ_BIND_LEN];
        uint8_t got = 0;
        if (radio_rx(in, sizeof(in), YJC_BIND_RX_TIMEOUT_US, &got) == ESP_OK && got == YJ_BIND_LEN &&
            yj_frame_type(in, got) == YJ_TYPE_BIND) {
            yj_bind_frame_t ack;
            if (yj_bind_decode(in, got, &ack) && ack.msg == YJ_BIND_MSG_ACCEPT) {
                memcpy(s_bind.addr, ack.addr, sizeof(s_bind.addr));
                s_bind.seed = ack.seed;
                if (bind_save() == ESP_OK) {
                    s_bind_valid = true;
                    s_bind_state = YJC_LINK_BIND_OK;
                } else {
                    /* 参数已生效但未落盘：本次上电可通信，下次需重新绑定 */
                    s_bind_valid = false;
                    s_bind_state = YJC_LINK_BIND_ERROR;
                }
                return true;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(YJC_BIND_RETRY_DELAY_MS));
    }
    s_bind_state = YJC_LINK_BIND_TIMEOUT;
    return false;
}

static void link_task(void *arg)
{
    (void)arg;
    /* 初值取中位：输入故障时首帧即为中性，不会把 0 当满舵发出去 */
    yjc_link_status_t st = {0};
    uint8_t hop = 0;
    TickType_t next = xTaskGetTickCount();

    for (;;) {
        /* 绑定态：暂停控制帧/跳频，结束后重置节拍与 hop（绑定信道从 hop0 起） */
        if (s_bind_state == YJC_LINK_BIND_RUNNING) {
            s_failsafe_pending = false;
            s_failsafe_pushed = false;
            (void)bind_cycle();
            /* 绑定循环改写了信道/地址/宽度：无论成败都恢复为绑定记录对应的控制参数 */
            if (radio_config(s_bind.addr, yj_hop_channel(s_bind.seed, 0u), YJ_LINK_HB_WIDTH) !=
                ESP_OK) {
                s_bind_state = YJC_LINK_BIND_ERROR;
            }
            hop = 0;
            next = xTaskGetTickCount();
            /* 绑定/恢复后诊断归零，首帧控制前 up 由真实心跳重新建立 */
            yj_lq_reset(&s_lq);
            last_hb_us = 0;
            st.tx = st.rx = st.tx_fail = st.echo_mismatch = 0;
            publish_bind();
            continue;
        }

        vTaskDelayUntil(&next, pdMS_TO_TICKS(4));

        uint8_t ch = yj_hop_channel(s_bind.seed, hop);

        if (s_failsafe_pending) {
            /* CFG 落在接收机驻留当前 hop 的窗口：本拍发 CFG，随后 hop 照常前移；
             * 接收机处理 CFG 后追到 hop+1，下拍控制帧与之对齐（发射失败保持 pending，下拍重试） */
            yj_cfg_frame_t cfg = {.seq = 1u};
            for (unsigned i = 0; i < YJ_CH_COUNT; i++) {
                cfg.us[i] = (i == 0u) ? 1000u : 1500u;
            }
            uint8_t cfg_buf[YJ_CFG_LEN];
            size_t n = yj_cfg_encode(cfg_buf, sizeof(cfg_buf), &cfg);
            if (radio_set_channel(ch) == ESP_OK) {
                st.channel = ch;
            } else {
                st.tx_fail++;
            }
            if (n == YJ_CFG_LEN && radio_tx(cfg_buf, (uint8_t)n) == ESP_OK) {
                s_failsafe_pending = false;
                s_failsafe_pushed = true;
                st.tx++;
            } else {
                st.tx_fail++; /* 保持 pending，下一拍重试 */
            }
        } else {
            /* 输入取自 svc_input 快照 + svc_model 映射（输入服务自持 4ms 节拍） */
            uint16_t us[YJC_MODEL_CHANNELS] = {0};
            bool in_ok = yjc_model_apply_channels(us);

            yj_ctrl_frame_t f;
            memset(&f, 0, sizeof(f));
            f.type = YJ_TYPE_CTRL;
            f.hop = hop;
            if (!in_ok) {
                f.flags |= YJ_CTRL_INPUT_STALE;
            }
            yjc_power_snapshot_t pw;
            if (yjc_power_snapshot(&pw)) {
                if (pw.low) {
                    f.flags |= YJ_CTRL_BATT_LOW;
                }
                if (pw.critical) {
                    f.flags |= YJ_CTRL_BATT_CRIT;
                }
            }
            if (in_ok) {
                for (unsigned i = 0; i < YJ_CH_COUNT && i < YJC_MODEL_CHANNELS; i++) {
                    int32_t v = ((int32_t)us[i] - 1500) * 2; /* 1000–2000µs → -1000..+1000 */
                    if (v > YJ_CH_RAW_MAX) {
                        v = YJ_CH_RAW_MAX;
                    }
                    if (v < YJ_CH_RAW_MIN) {
                        v = YJ_CH_RAW_MIN;
                    }
                    f.ch[i] = (int16_t)v;
                }
            }

            uint8_t frame[YJ_CTRL_MIN_LEN];
            if (yj_ctrl_encode(frame, sizeof(frame), &f) == YJ_CTRL_MIN_LEN) {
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
                        /* 仅检出来自 rx 的过期应答（rx 回传的是收帧时的 hop）；
                         * 主站是 hop 权威，不回退 —— 失步自愈由 rx 追信道/扫频完成。 */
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
        }

        /* 控制帧与 CFG 均占用当前 hop：每拍结束前移，接收机按 +1 追信道 */
        hop++;

        /* 1s 内收到过有效心跳才算链路 up */
        int64_t now_us = esp_timer_get_time();
        st.up = (last_hb_us != 0) && (now_us - last_hb_us < 1000000);
        st.lq_down = yj_lq_pct(&s_lq);
        st.hop = hop;
        st.bind = s_bind_state;
        st.bind_valid = s_bind_valid;
        st.bind_stored = s_bind_stored;

        if (st.up) {
            if (!s_failsafe_pushed) {
                s_failsafe_pending = true; /* up 边沿：下一拍下发一次预设 */
            }
        } else if (s_failsafe_pushed &&
                   (last_hb_us == 0 || now_us - last_hb_us > YJC_FAILSAFE_DOWN_RESET_US)) {
            s_failsafe_pushed = false; /* 断链 >2s 后恢复，重新允许下发 */
        }

        /* 快照一次性写入，读端临界区拷贝，避免撕裂 */
        portENTER_CRITICAL(&s_status_mux);
        s_status = st;
        portEXIT_CRITICAL(&s_status_mux);
    }
}

esp_err_t yjc_link_init(void)
{
    yj_lq_reset(&s_lq);
    s_bind_state = YJC_LINK_BIND_IDLE;
    bind_load();
    portENTER_CRITICAL(&s_status_mux);
    memset(&s_status, 0, sizeof(s_status));
    s_status.bind = s_bind_state;
    s_status.bind_valid = s_bind_valid;
    s_status.bind_stored = s_bind_stored;
    portEXIT_CRITICAL(&s_status_mux);
    return radio_config(s_bind.addr, yj_hop_channel(s_bind.seed, 0u), YJ_LINK_HB_WIDTH);
}

esp_err_t yjc_link_start(void)
{
    if (s_task != NULL) {
        return ESP_OK;
    }
    if (xTaskCreatePinnedToCore(link_task, "svc_link", 4096, NULL, 21, &s_task, 1) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "link task started (4ms, ch=%u, valid=%d)", yj_hop_channel(s_bind.seed, 0),
             s_bind_valid);
    return ESP_OK;
}

esp_err_t yjc_link_bind_start(void)
{
    if (s_task == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_bind_state == YJC_LINK_BIND_RUNNING) {
        return ESP_OK;
    }
    s_bind_state = YJC_LINK_BIND_RUNNING;
    publish_bind();
    ESP_LOGI(TAG, "bind start (rx must be in bind mode)");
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
