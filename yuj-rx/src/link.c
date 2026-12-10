#include "link.h"

#include <stdbool.h>
#include <string.h>

#include "clk.h"
#include "flashcfg.h"
#include "nrf24.h"
#include "pwm.h"
#include "rx_hw.h"
#include "yj_fhss.h"
#include "yj_link.h"
#include "yj_protocol.h"

_Static_assert(YJ_LINK_CTRL_WIDTH == YJ_CTRL_MIN_LEN, "ctrl width mismatch");
_Static_assert(YJ_LINK_HB_WIDTH == YJ_HB_LEN, "hb width mismatch");
_Static_assert(YJ_CFG_LEN == YJ_LINK_CTRL_WIDTH, "cfg/ctrl radio payload width mismatch");

static yjr_link_stat_t s_stat;
static uint32_t s_win_frames;
static uint8_t s_hop; /* 最近一次收到的 hop */
static bool s_synced;
static uint32_t s_last_rx_us;

static uint8_t s_armed_hop; /* 当前监听信道对应的 hop */
static uint8_t s_sweep_idx; /* 0 = 未扫频；1..YJ_HOP_COUNT */
static uint32_t s_sweep_until_us;
static uint32_t s_last_arm_us;

/* ---- failsafe：ISR 判定（只写标志），主循环执行预设 ---- */
static volatile uint32_t s_last_rx_ms; /* 最近一次有效帧的 yjr_g_ms */
static volatile bool s_failsafe_flag;  /* 链路已建立且超时未收到有效帧 */
static volatile bool s_failsafe_pending; /* “刚进入 failsafe” 边沿，主循环取走 */
static volatile bool s_link_enabled;     /* 收到过有效控制帧后才开始判定 */
static bool s_pwm_enabled;               /* INIT 不输出，首个有效控制帧放行 */
static uint16_t s_failsafe_us[YJ_CH_COUNT];
static volatile uint16_t s_failsafe_ms;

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
    s_last_rx_ms = 0u;
    s_failsafe_flag = false;
    s_failsafe_pending = false;
    s_link_enabled = false;
    s_pwm_enabled = false;
    s_failsafe_ms = 500u;
    for (unsigned i = 0; i < YJ_CH_COUNT; i++) {
        s_failsafe_us[i] = (i == 0u) ? 1000u : 1500u;
    }
    rx_arm(yj_hop_channel(YJ_LINK_SEED_DEFAULT, s_armed_hop));
}

void yjr_link_tick_1ms(void)
{
    /* ISR：只置标志；主循环负责应用预设与 LED（law：ISR 不阻塞不打印） */
    if (s_link_enabled && !s_failsafe_flag &&
        (yjr_g_ms - s_last_rx_ms) >= s_failsafe_ms) {
        s_failsafe_flag = true;
        s_failsafe_pending = true;
    }
}

bool yjr_link_failsafe_take(void)
{
    uint32_t primask = rx_irq_save();
    bool pending = s_failsafe_pending;
    s_failsafe_pending = false;
    rx_irq_restore(primask);
    return pending;
}

bool yjr_link_failsafe_active(void)
{
    return s_failsafe_flag;
}

uint16_t yjr_link_failsafe_us(unsigned ch)
{
    if (ch < 1u || ch > YJ_CH_COUNT) {
        return 1500u;
    }
    return s_failsafe_us[ch - 1u];
}

void yjr_link_set_failsafe(const uint16_t us[YJ_CH_COUNT], uint16_t ms)
{
    for (unsigned i = 0; i < YJ_CH_COUNT; i++) {
        uint16_t v = us[i];
        if (v < 1000u) {
            v = 1000u;
        }
        if (v > 2000u) {
            v = 2000u;
        }
        s_failsafe_us[i] = v;
    }
    if (ms != 0u) {
        s_failsafe_ms = ms;
    }
}

/* 有效控制帧：刷新超时基准、退出 failsafe、首次放行 PWM 输出。
 * 先写 last_rx 再清 flag：ISR 只会在超时（last_rx 旧）时置位，故清 pending 安全。 */
static void on_control_rx(void)
{
    s_last_rx_ms = yjr_g_ms;
    s_link_enabled = true;
    s_failsafe_flag = false;
    s_failsafe_pending = false; /* 帧已恢复，丢弃尚未消费的进入事件 */
    if (!s_pwm_enabled) {
        yjr_pwm_enable(true);
        s_pwm_enabled = true;
    }
}

static void handle_ctrl(const uint8_t *buf)
{
    yj_ctrl_frame_t f;
    if (!yj_ctrl_decode(buf, YJ_LINK_CTRL_WIDTH, &f)) {
        s_stat.rx_bad++;
        return;
    }
    uint32_t t_rx = yjr_us_now();
    s_stat.rx_frames++;
    s_hop = f.hop;
    s_synced = true;
    s_stat.last_hop = f.hop;
    s_win_frames++;
    on_control_rx();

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
    s_sweep_until_us = 0u;
    s_armed_hop = (uint8_t)(f.hop + 1u);
    rx_arm(yj_hop_channel(YJ_LINK_SEED_DEFAULT, s_armed_hop));
}

static void handle_cfg(const uint8_t *buf)
{
    yj_cfg_frame_t f;
    if (!yj_cfg_decode(buf, YJ_CFG_LEN, &f)) {
        s_stat.rx_bad++;
        return;
    }
    s_stat.rx_frames++;
    /* CFG 也是有效下行帧：刷新 failsafe 基准，但不放行 PWM（输出仍等控制帧） */
    s_last_rx_ms = yjr_g_ms;
    s_link_enabled = true;

    yjr_link_set_failsafe(f.us, s_failsafe_ms); /* 本版超时固定 500ms，待配置化 */
    yjr_cfg_t *cfg = yjr_flashcfg();
    memcpy(cfg->failsafe_us, f.us, sizeof cfg->failsafe_us);
    (void)yjr_flashcfg_save(); /* 内容未变时内部直接返回，不擦写 */

    /* 擦写期间 Flash 取指停顿会丢 SysTick 拍、射频未布防：强制重扫，
     * 收到下个控制帧即按 hop 重新对齐 */
    s_synced = false;
    s_sweep_idx = 0u;
    s_sweep_until_us = 0u;
    s_last_arm_us = 0u;
    s_armed_hop = (uint8_t)(s_armed_hop + 1u);
    rx_arm(yj_hop_channel(YJ_LINK_SEED_DEFAULT, s_armed_hop));
}

void yjr_link_poll(void)
{
    uint8_t buf[YJ_LINK_CTRL_WIDTH];
    if (yjr_nrf24_get_payload(buf, sizeof(buf))) {
        uint8_t type = yj_frame_type(buf, sizeof(buf));
        if (type == YJ_TYPE_CTRL) {
            handle_ctrl(buf);
        } else if (type == YJ_TYPE_CFG) {
            handle_cfg(buf);
        } else {
            s_stat.rx_bad++;
        }
        return;
    }

    uint32_t now = yjr_us_now();

    /* 逐拍追信道：静默 4.5ms 起每 4ms 时基前进一个 hop，覆盖全部预测静默（≤400ms） */
    if (s_synced && (now - s_last_rx_us) >= 4500u && (now - s_last_rx_us) < 400000u &&
        (s_last_arm_us == 0u || (now - s_last_arm_us) >= 4000u) &&
        (uint8_t)(s_armed_hop - s_hop) < 100u) {
        s_armed_hop++;
        rx_arm(yj_hop_channel(YJ_LINK_SEED_DEFAULT, s_armed_hop));
        s_last_arm_us = now;
    }

    /* 失步重同步：>400ms 无帧（追信道已到预测静默尽头），非阻塞地按跳频序列逐信道试探 */
    if ((now - s_last_rx_us) >= 400000u) {
        if (s_sweep_idx == 0u) {
            s_sweep_idx = 1u;
        }
        if ((int32_t)(now - s_sweep_until_us) < 0) {
            return; /* 本信道窗口未到 */
        }
        uint8_t ch = yj_hop_channel(YJ_LINK_SEED_DEFAULT, (uint8_t)(s_hop + s_sweep_idx));
        rx_arm(ch);
        /* 1550µs 驻留：>19B 帧 ≈0.86ms 空中；120 信道一轮 180ms→186ms，
         * 186/4=46.5 非整数，避免每轮与 master 4ms 节拍同相位 */
        s_sweep_until_us = now + 1550u;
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
