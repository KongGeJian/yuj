#include "svc_link.h"

#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal_radio.h"
#include "svc_input.h"
#include "svc_model.h"
#include "svc_power.h"
#include "yj_fhss.h"
#include "yj_link.h"
#include "yj_lq.h"
#include "yj_protocol.h"
#include "yjc_events.h"

ESP_EVENT_DEFINE_BASE(YJC_EVENT_LINK);

static const char *TAG = "svc_link";

#define YJC_BIND_TRIES          40u /* 40×(tx + 50ms rx + 100ms) ≈ 6s */
#define YJC_BIND_RX_TIMEOUT_US  50000u
#define YJC_BIND_RETRY_DELAY_MS 100u
#define YJC_BIND_ROUND_GAP_MS   1000u /* 轮间间隔：本拍不搜，LED 蓝慢呼吸 */
#define YJC_BIND_CONFIRM_TRIES  5u    /* CONFIRM 重发次数（类 TCP 重传，降低末帧丢失） */
#define YJC_BIND_CONFIRM_GAP_MS 20u
/* up 门限 1s + 2s 确认：断链 >2s 后才允许下一次 up 重新下发，单次丢包不重发 */
#define YJC_FAILSAFE_DOWN_RESET_US 2000000

static yjc_link_status_t s_status;
static portMUX_TYPE s_status_mux = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t s_task;
static yj_lq_t s_lq;
/* 最近一次有效心跳时刻（仅链路任务写，up 判定经 status 快照发布） */
static int64_t last_hb_us;

/* 当前模型绑定的对端参数（持久化在 svc_model，模型切换/重绑后同步） */
static uint8_t s_peer_addr[YJ_LINK_ADDR_LEN];
static uint32_t s_peer_seed;
static uint8_t s_peer_model_idx;
static bool s_bind_valid;        /* 当前模型存在绑定配置（内部用于切换模型判定） */
static uint8_t s_bind_model_idx; /* 发起绑定时锁定的目标模型 */
static uint8_t s_bind_round;     /* 当前绑定轮次 1..YJC_LINK_BIND_ROUNDS（仅链路任务写） */
static bool s_bind_pause;        /* 轮间间隔中（1s，LED 显示蓝慢呼吸） */
static volatile uint8_t s_bind_state = YJ_LINK_BIND_IDLE;

/* failsafe 下发（仅链路任务访问） */
static bool s_failsafe_pending; /* 下一拍用 CFG 帧占位代替控制帧 */
static bool s_failsafe_pushed;  /* 本次 up 已下发过预设 */

static void publish_bind(void)
{
    portENTER_CRITICAL(&s_status_mux);
    /* 绑定期暂停控制帧/心跳，链路必然不在线；立即清 up 避免 UI/CLI 沿用旧快照 */
    s_status.up = false;
    s_status.bind = s_bind_state;
    s_status.bind_round = s_bind_round;
    s_status.bind_pause = s_bind_pause;
    portEXIT_CRITICAL(&s_status_mux);
}

static void clear_peer(void)
{
    memset(s_peer_addr, 0, sizeof(s_peer_addr));
    s_peer_seed = 0u;
    s_bind_valid = false;
}

/* 以当前模型绑定刷新运行时对端参数；无绑定则清空参数（未绑定不建链） */
static void sync_peer_from_current(void)
{
    s_peer_model_idx = yjc_model_current_index();
    yjc_model_binding_t b;
    if (yjc_model_binding_get(s_peer_model_idx, &b)) {
        memcpy(s_peer_addr, b.addr, sizeof(s_peer_addr));
        s_peer_seed = b.seed;
        s_bind_valid = true;
    } else {
        clear_peer();
    }
}

/*
 * 绑定循环：在绑定信道用固定地址交换地址/种子。
 * 成功后把 ACCEPT 参数写入发起绑定时的模型并持久化。
 * 返回是否收到 ACCEPT；失败原因由 s_bind_state 区分 error/timeout。
 */
static uint32_t link_rand_u32(void *ctx)
{
    (void)ctx;
    return esp_random();
}

static bool bind_cycle(void)
{
    static const uint8_t bind_addr[5] = YJ_LINK_BIND_ADDR;
    yj_bind_frame_t req = {.msg = YJ_BIND_MSG_REQUEST};
    /* 随机 addr/seed/txid 的生成与约束统一在 yuj-common（yj_link_bind_params_*） */
    if (!yj_link_bind_params_generate(link_rand_u32, NULL, req.addr, &req.seed, &req.txid)) {
        s_bind_state = YJ_LINK_BIND_ERROR;
        return false;
    }

    uint8_t out[YJ_BIND_LEN];
    if (yj_bind_encode(out, sizeof(out), &req) != YJ_BIND_LEN ||
        radio_config(bind_addr, YJ_LINK_BIND_CH, YJ_LINK_CTRL_WIDTH) != ESP_OK) {
        s_bind_state = YJ_LINK_BIND_ERROR;
        return false;
    }

    for (unsigned i = 0; i < YJC_BIND_TRIES; i++) {
        (void)radio_tx(out, (uint8_t)sizeof(out));
        uint8_t in[YJ_BIND_LEN];
        uint8_t got = 0;
        if (radio_rx(in, sizeof(in), YJC_BIND_RX_TIMEOUT_US, &got) == ESP_OK && got == YJ_BIND_LEN &&
            yj_frame_type(in, got) == YJ_TYPE_BIND) {
            yj_bind_frame_t ack;
            if (yj_bind_decode(in, got, &ack) && ack.msg == YJ_BIND_MSG_ACCEPT &&
                yj_link_bind_params_valid(ack.addr, ack.seed, ack.txid) && ack.txid == req.txid &&
                ack.seed == req.seed && memcmp(ack.addr, req.addr, YJ_LINK_ADDR_LEN) == 0) {
                if (yjc_model_binding_set(s_bind_model_idx, ack.addr, ack.seed) == ESP_OK) {
                    s_bind_state = YJ_LINK_BIND_OK;
                    /* 第三次握手：发送 CONFIRM（ACK），接收机收到后才提交 Flash */
                    yj_bind_frame_t cf = {.msg = YJ_BIND_MSG_CONFIRM, .seed = req.seed, .txid = req.txid};
                    memcpy(cf.addr, req.addr, sizeof cf.addr);
                    uint8_t cf_buf[YJ_BIND_LEN];
                    if (yj_bind_encode(cf_buf, sizeof(cf_buf), &cf) == YJ_BIND_LEN) {
                        for (unsigned k = 0; k < YJC_BIND_CONFIRM_TRIES; k++) {
                            (void)radio_tx(cf_buf, (uint8_t)sizeof(cf_buf));
                            if (k + 1u < YJC_BIND_CONFIRM_TRIES) {
                                vTaskDelay(pdMS_TO_TICKS(YJC_BIND_CONFIRM_GAP_MS));
                            }
                        }
                    }
                    (void)esp_event_post(YJC_EVENT_LINK, YJC_BIND_OK, NULL, 0, 0);
                } else {
                    s_bind_state = YJ_LINK_BIND_ERROR;
                }
                return true;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(YJC_BIND_RETRY_DELAY_MS));
    }
    s_bind_state = YJ_LINK_BIND_TIMEOUT;
    return false;
}

static void link_task(void *arg)
{
    (void)arg;
    yjc_link_status_t st = {0};
    uint8_t hop = 0;
    bool was_up = false;
    TickType_t next = xTaskGetTickCount();

    for (;;) {
        /* 绑定态：暂停控制帧/跳频，结束后重置节拍与 hop（绑定信道从 hop0 起） */
        if (s_bind_state == YJ_LINK_BIND_RUNNING) {
            s_failsafe_pending = false;
            s_failsafe_pushed = false;
            was_up = false; /* 主动绑定不属于意外断链，不触发断链反馈 */
            publish_bind(); /* 覆盖启动绑定瞬间可能刚发布的 up=true 快照 */
            while (s_bind_round <= YJC_LINK_BIND_ROUNDS) {
                (void)bind_cycle(); /* 成功 → OK；编码/射频/保存失败 → ERROR；无应答 → TIMEOUT */
                if (s_bind_state != YJ_LINK_BIND_TIMEOUT || s_bind_round >= YJC_LINK_BIND_ROUNDS) {
                    break;
                }
                s_bind_round++;
                s_bind_state = YJ_LINK_BIND_RUNNING;
                s_bind_pause = true;
                publish_bind();
                vTaskDelay(pdMS_TO_TICKS(YJC_BIND_ROUND_GAP_MS));
                s_bind_pause = false;
                publish_bind();
            }
            if (s_bind_state == YJ_LINK_BIND_TIMEOUT) {
                (void)esp_event_post(YJC_EVENT_LINK, YJC_BIND_TIMEOUT, NULL, 0, 0);
            }
            s_bind_round = 0;
            s_bind_pause = false;
            sync_peer_from_current();
            /* 绑定循环改写了信道/地址/宽度：成功后恢复当前模型绑定参数；未绑定不配置/不发帧 */
            if (s_bind_valid &&
                radio_config(s_peer_addr, yj_hop_channel(s_peer_seed, 0u), YJ_LINK_HB_WIDTH) != ESP_OK) {
                s_bind_state = YJ_LINK_BIND_ERROR;
            }
            hop = 0;
            next = xTaskGetTickCount();
            /* 绑定/恢复后诊断归零，首帧控制前 up 由真实心跳重新建立 */
            yj_lq_reset(&s_lq);
            last_hb_us = 0;
            st.tx = st.rx = st.tx_bad = st.up_bad = st.echo_mismatch = 0;
            publish_bind();
            continue;
        }

        /* 模型切换 / 绑定变更：同步当前模型对端参数 */
        uint8_t cur_model = yjc_model_current_index();
        yjc_model_binding_t cur_binding;
        bool cur_bound = yjc_model_binding_get(cur_model, &cur_binding);
        bool peer_same = (cur_bound == s_bind_valid);
        if (peer_same && cur_bound) {
            peer_same =
                memcmp(cur_binding.addr, s_peer_addr, sizeof(s_peer_addr)) == 0 && cur_binding.seed == s_peer_seed;
        }
        if (!peer_same) {
            sync_peer_from_current();
            s_bind_state = s_bind_valid ? YJ_LINK_BIND_OK : YJ_LINK_BIND_IDLE;
            hop = 0;
            next = xTaskGetTickCount();
            s_failsafe_pending = false;
            s_failsafe_pushed = false;
            yj_lq_reset(&s_lq);
            last_hb_us = 0;
            st.tx = st.rx = st.tx_bad = st.up_bad = st.echo_mismatch = 0;
            st.up = false;
            st.hop = 0;
            if (s_bind_valid) {
                st.channel = yj_hop_channel(s_peer_seed, 0u);
                if (radio_config(s_peer_addr, st.channel, YJ_LINK_HB_WIDTH) != ESP_OK) {
                    s_bind_state = YJ_LINK_BIND_ERROR;
                }
            } else {
                st.channel = 0;
            }
            publish_bind();
        } else if (cur_model != s_peer_model_idx) {
            /* 同一对端下切换模型：保持链路，重新下发该模型的 failsafe 预设 */
            s_peer_model_idx = cur_model;
            s_failsafe_pushed = false;
            s_failsafe_pending = false;
        }

        vTaskDelayUntil(&next, pdMS_TO_TICKS(4));

        if (s_bind_valid) {
            uint8_t ch = yj_hop_channel(s_peer_seed, hop);

            if (s_failsafe_pending) {
                /* CFG 落在接收机驻留当前 hop 的窗口：本拍发 CFG，随后 hop 照常前移；
                 * 接收机处理 CFG 后追到 hop+1，下拍控制帧与之对齐（发射失败保持 pending，下拍重试） */
                yj_cfg_frame_t cfg = {.seq = 1u};
                const yjc_model_t *m = yjc_model_current();
                for (unsigned i = 0; i < YJ_CH_COUNT; i++) {
                    uint16_t us = (i < YJC_MODEL_CHANNELS) ? m->failsafe_us[i] : 1500u;
                    if (us < 1000u) {
                        us = 1000u;
                    }
                    if (us > 2000u) {
                        us = 2000u;
                    }
                    cfg.us[i] = us;
                }
                uint8_t cfg_buf[YJ_CFG_LEN];
                size_t n = yj_cfg_encode(cfg_buf, sizeof(cfg_buf), &cfg);
                if (radio_set_channel(ch) == ESP_OK) {
                    st.channel = ch;
                } else {
                    st.tx_bad++;
                }
                if (n == YJ_CFG_LEN && radio_tx(cfg_buf, (uint8_t)n) == ESP_OK) {
                    s_failsafe_pending = false;
                    s_failsafe_pushed = true;
                    st.tx++;
                } else {
                    st.tx_bad++; /* 保持 pending，下一拍重试 */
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
                    /* 输入不可用：通道保持中性(0)，置 STALE 提示接收机 */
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
                        st.tx_bad++;
                    }
                    if (radio_tx(frame, sizeof(frame)) == ESP_OK) {
                        st.tx++;
                    } else {
                        st.tx_bad++;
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
                        st.up_bad++;
                        yj_lq_add(&s_lq, false);
                    }
                } else {
                    yj_lq_add(&s_lq, false);
                }
            }

            /* 控制帧与 CFG 均占用当前 hop：每拍结束前移，接收机按 +1 追信道 */
            hop++;
        } /* 未绑定模型不发射：仅允许通过绑定页发起 BIND 握手 */

        /* 1s 内收到过有效心跳才算链路 up */
        int64_t now_us = esp_timer_get_time();
        st.up = (last_hb_us != 0) && (now_us - last_hb_us < 1000000);
        st.lq_down = yj_lq_pct(&s_lq);
        st.hop = hop;
        st.bind = s_bind_state;
        st.bind_round = s_bind_round;
        st.bind_pause = s_bind_pause;

        if (st.up != was_up) {
            was_up = st.up;
            (void)esp_event_post(YJC_EVENT_LINK, st.up ? YJC_LINK_UP : YJC_LINK_DOWN, NULL, 0, 0);
        }

        if (st.up) {
            if (!s_failsafe_pushed) {
                s_failsafe_pending = true; /* up 边沿：下一拍下发一次预设 */
            }
        } else if (s_failsafe_pushed && (last_hb_us == 0 || now_us - last_hb_us > YJC_FAILSAFE_DOWN_RESET_US)) {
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
    s_bind_round = 0;
    s_bind_pause = false;
    sync_peer_from_current();
    s_bind_state = s_bind_valid ? YJ_LINK_BIND_OK : YJ_LINK_BIND_IDLE;
    portENTER_CRITICAL(&s_status_mux);
    memset(&s_status, 0, sizeof(s_status));
    s_status.bind = s_bind_state;
    s_status.bind_round = s_bind_round;
    s_status.bind_pause = s_bind_pause;
    portEXIT_CRITICAL(&s_status_mux);
    if (!s_bind_valid) {
        return ESP_OK; /* 未绑定不配置正常链路射频 */
    }
    return radio_config(s_peer_addr, yj_hop_channel(s_peer_seed, 0u), YJ_LINK_HB_WIDTH);
}

esp_err_t yjc_link_start(void)
{
    if (s_task != NULL) {
        return ESP_OK;
    }
    if (xTaskCreatePinnedToCore(link_task, "svc_link", 4096, NULL, 21, &s_task, 1) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    ESP_LOGI(TAG, "link task started (4ms, bound=%d)", s_bind_valid);
    return ESP_OK;
}

esp_err_t yjc_link_bind_start(void)
{
    if (s_task == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_bind_state == YJ_LINK_BIND_RUNNING) {
        return ESP_OK;
    }
    s_bind_model_idx = yjc_model_current_index();
    s_bind_round = 1;
    s_bind_pause = false;
    s_bind_state = YJ_LINK_BIND_RUNNING;
    publish_bind();
    ESP_LOGI(TAG, "bind start (model=%u, rx must be in bind mode)", s_bind_model_idx);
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
