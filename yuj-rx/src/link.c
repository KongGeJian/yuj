#include "link.h"

#include <stdbool.h>

#include "clk.h"
#include "nrf24.h"
#include "pwm.h"
#include "yj_fhss.h"
#include "yj_link.h"
#include "yj_protocol.h"

_Static_assert(YJ_LINK_CTRL_WIDTH == YJ_CTRL_MIN_LEN, "ctrl width mismatch");
_Static_assert(YJ_LINK_HB_WIDTH == YJ_HB_LEN, "hb width mismatch");

static yjr_link_stat_t s_stat;
static uint32_t s_win_frames;
static uint8_t s_hop;       /* 最近一次收到的 hop */
static bool s_synced;
static uint32_t s_last_rx_us;

static uint8_t s_armed_hop;      /* 当前监听信道对应的 hop */
static uint8_t s_sweep_idx;      /* 0 = 未扫频；1..YJ_HOP_COUNT */
static uint32_t s_sweep_until_us;
static uint32_t s_last_arm_us;

/* 先 CE 低进入待机再改信道，否则 nRF24 忽略 RF_CH 写入 */
static void rx_arm(uint8_t channel)
{
    yjr_nrf24_ce_low();
    yjr_nrf24_set_channel(channel);
    yjr_nrf24_mode_rx(); /* CE 高 */
    s_stat.channel = channel;
}

static uint16_t ch_to_us(int16_t ch)
{
    int32_t us = 1500 + ch / 2;
    if (us < 1000) {
        us = 1000;
    }
    if (us > 2000) {
        us = 2000;
    }
    return (uint16_t)us;
}

void yjr_link_init(void)
{
    static const uint8_t addr[5] = YJ_LINK_ADDR;
    yjr_nrf24_config(addr, YJ_LINK_CH_DEFAULT);
    yjr_nrf24_write_reg(0x11u, YJ_LINK_CTRL_WIDTH); /* RX_PW_P0 */
    s_hop = 0u;
    s_synced = false;
    s_armed_hop = 0u;
    s_sweep_idx = 0u;
    s_sweep_until_us = 0u;
    s_last_arm_us = 0u; /* 时基可能未初始化，追信道守卫容忍 0 */
    rx_arm(yj_hop_channel(YJ_LINK_SEED_DEFAULT, s_armed_hop));
}

void yjr_link_poll(void)
{
    uint8_t buf[YJ_LINK_CTRL_WIDTH];
    if (yjr_nrf24_get_payload(buf, sizeof(buf))) {
        uint32_t t_rx = yjr_us_now();
        yj_ctrl_frame_t f;
        if (!yj_ctrl_decode(buf, sizeof(buf), &f)) {
            s_stat.rx_bad++;
            return;
        }
        s_stat.rx_frames++;
        s_hop = f.hop;
        s_synced = true;
        s_stat.last_hop = f.hop;
        s_win_frames++;

        for (unsigned i = 0; i < 8u; i++) {
            yjr_pwm_set(i + 1u, ch_to_us(f.ch[i]));
        }

        /* 心跳回传：等主站切到 PRX 后立即应答（应答保护窗） */
        while ((yjr_us_now() - t_rx) < YJ_LINK_REPLY_GUARD_US) {
        }
        yj_hb_frame_t hb = {
            .batt_cv = 0u, /* 原型无电池采样，占位 */
            .flags = 0u,
            .lq_up = s_stat.lq_up,
            .hop_echo = f.hop,
        };
        uint8_t out[YJ_LINK_HB_WIDTH];
        if (yj_hb_encode(out, sizeof(out), &hb) == YJ_LINK_HB_WIDTH) {
            /* 5B@250kbps 空中时长 ≈452µs，800µs 超时留足余量且远小于 4ms 帧周期 */
            if (yjr_nrf24_send(out, sizeof(out), 800u)) {
                s_stat.hb_tx++;
            } else {
                s_stat.hb_fail++;
            }
        }
        uint32_t now = yjr_us_now();
        s_last_rx_us = now;
        s_last_arm_us = now;
        s_sweep_idx = 0u;
        s_armed_hop = (uint8_t)(f.hop + 1u);
        rx_arm(yj_hop_channel(YJ_LINK_SEED_DEFAULT, s_armed_hop));
        return;
    }

    uint32_t now = yjr_us_now();

    /* 逐拍追信道：静默 4.5ms 起每 4ms 时基前进一个 hop，最多追 4 拍 */
    if (s_synced && (now - s_last_rx_us) >= 4500u && (now - s_last_rx_us) < 20000u &&
        (s_last_arm_us == 0u || (now - s_last_arm_us) >= 4000u) &&
        (uint8_t)(s_armed_hop - s_hop) < 4u) {
        s_armed_hop++;
        rx_arm(yj_hop_channel(YJ_LINK_SEED_DEFAULT, s_armed_hop));
        s_last_arm_us = now;
    }

    /* 失步重同步：>20ms 无帧，非阻塞地按跳频序列逐信道试探 */
    if (!s_synced || (now - s_last_rx_us) >= 20000u) {
        if (s_sweep_idx == 0u) {
            s_sweep_idx = 1u;
        }
        if ((int32_t)(now - s_sweep_until_us) < 0) {
            return; /* 本信道窗口未到 */
        }
        uint8_t ch = yj_hop_channel(YJ_LINK_SEED_DEFAULT, (uint8_t)(s_hop + s_sweep_idx));
        rx_arm(ch);
        /* 1500µs：>19B 帧 ≈0.86ms 空中 + 与 4ms 节拍非整除以避免相位锁 */
        s_sweep_until_us = now + 1500u;
        if (++s_sweep_idx > YJ_HOP_COUNT) {
            s_sweep_idx = 1u;
        }
    }
}

void yjr_link_stat(yjr_link_stat_t *out)
{
    *out = s_stat;
}

/* 1s 窗口：上行 LQ（由主循环每秒调用一次）；原型用 1s 墙钟窗口近似；完整 yj_lq 滑窗用于 core 侧/P4 */
void yjr_link_tick_1s(uint32_t now_ms)
{
    (void)now_ms;
    uint32_t lq = (s_win_frames * 100u + 125u) / 250u; /* 四舍五入，与 yj_lq 一致 */
    s_stat.lq_up = (uint8_t)(lq > 100u ? 100u : lq);
    s_win_frames = 0u;
}
