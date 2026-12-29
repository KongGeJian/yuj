#include "link.h"

#include <stdbool.h>
#include <string.h>

#include "timebase.h"
#include "flashcfg.h"
#include "nrf24.h"
#include "pwm.h"
#include "yjr_irq.h"
#include "yj_fhss.h"
#include "yj_link.h"
#include "yj_protocol.h"
#include "yuj_version.h"

_Static_assert(YJ_LINK_CTRL_WIDTH == YJ_CTRL_MIN_LEN, "ctrl width mismatch");
_Static_assert(YJ_LINK_HB_WIDTH == YJ_HB_LEN, "hb width mismatch");
_Static_assert(YJ_CFG_LEN == YJ_LINK_CTRL_WIDTH, "cfg/ctrl radio payload width mismatch");

_Static_assert(YJ_BIND_LEN == YJ_LINK_CTRL_WIDTH, "bind/ctrl radio payload width mismatch");
#define YJR_EXPECTED_PROTOCOL_VERSION 3
_Static_assert(YJ_PROTOCOL_VERSION == YJR_EXPECTED_PROTOCOL_VERSION,
               "yuj-common YJ_PROTOCOL_VERSION 已变更：双端同改后 bump rx 期望值");

#define YJR_FRAME_PERIOD_US         4000u   /* 主站 TDMA 帧周期 */
#define YJR_MISS_GUARD_US           1500u   /* 预期到达后等待余量，再按绝对时间预测下一拍 */
#define YJR_RESYNC_MAX_US           400000u /* 超过 400ms 无帧转全信道扫频 */
#define YJR_SWEEP_DWELL_US          1550u   /* 每信道驻留：>19B 帧≈0.86ms，一轮 186ms */
#define YJR_BIND_TIMEOUT_MS         30000u  /* 绑定模式无有效交互超时退出 */
#define YJR_BIND_PENDING_TIMEOUT_MS 2000u   /* 已回 ACCEPT 等待 CONFIRM 的最长时间 */
static yjr_link_stat_t s_stat;
static uint32_t s_win_frames;
static uint32_t s_seed; /* 绑定后由 flashcfg 覆盖 */
static uint8_t s_hop;   /* 最近一次收到的 hop */
static bool s_synced;
static uint64_t s_frame_us; /* 最近一帧到达时刻（t_rx），失步预测的绝对时间锚点 */
static bool s_bind_active;
static bool s_bound;                      /* 当前 Flash 配置为有效绑定；未绑定不接收控制帧 */
static yj_link_bind_state_t s_bind_state; /* 共享绑定状态枚举 */
static uint32_t s_bind_start_ms;          /* 进入绑定模式的 yjr_ms_now() */
static bool s_bind_pending;               /* 已回 ACCEPT、等待 CONFIRM 的候选绑定 */
static uint8_t s_pending_addr[YJ_LINK_ADDR_LEN];
static uint32_t s_pending_seed;
static uint32_t s_pending_txid;
static uint32_t s_pending_ms;

static uint8_t s_armed_hop; /* 当前监听信道对应的 hop */
static uint8_t s_sweep_idx; /* 0 = 未扫频；1..YJ_HOP_COUNT */
static uint64_t s_sweep_until_us;

/* ---- failsafe：ISR 判定（只写标志），主循环执行预设 ---- */
static volatile uint32_t s_last_rx_ms;   /* 最近一次有效帧的 yjr_ms_now() */
static volatile bool s_failsafe_flag;    /* 链路已建立且超时未收到有效帧 */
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
    /* 只初始化 RAM 状态；射频参数一律由 yjr_link_apply_cfg()（或绑定模式）配置 */
    s_seed = 0u;
    s_hop = 0u;
    s_synced = false;
    s_armed_hop = 0u;
    s_sweep_idx = 0u;
    s_sweep_until_us = 0u;
    s_last_rx_ms = 0u;
    s_frame_us = 0u;
    s_bind_active = false;
    s_bound = false;
    s_bind_state = (yjr_flashcfg_from_flash() && yjr_flashcfg()->bound != 0u) ? YJ_LINK_BIND_OK : YJ_LINK_BIND_IDLE;
    s_bind_start_ms = 0u;
    s_bind_pending = false;
    s_failsafe_flag = false;
    s_failsafe_pending = false;
    s_link_enabled = false;
    s_pwm_enabled = false;
    s_failsafe_ms = 500u;
    for (unsigned i = 0; i < YJ_CH_COUNT; i++) {
        s_failsafe_us[i] = (i == 0u) ? 1000u : 1500u;
    }
}

void yjr_link_apply_cfg(void)
{
    yjr_cfg_t *cfg = yjr_flashcfg();
    s_seed = cfg->seed;
    s_bound = cfg->bound != 0u;
    s_bind_active = false;
    s_bind_pending = false;

    s_hop = 0u;
    s_synced = false;
    s_armed_hop = 0u;
    s_sweep_idx = 0u;
    s_sweep_until_us = 0u;
    s_last_rx_ms = 0u;
    s_frame_us = 0u;
    s_win_frames = 0u;
    s_failsafe_flag = false;
    s_failsafe_pending = false;
    s_link_enabled = false;

    /* INIT 行为：未收到首个有效控制帧前不输出 */
    yjr_pwm_enable(false);
    s_pwm_enabled = false;
    if (!s_bound) {
        return; /* 未绑定不配置/不守听正常链路，只允许 PB11 绑定 */
    }
    yjr_nrf24_config(cfg->addr, yj_hop_channel(cfg->seed, 0u));
    yjr_nrf24_write_reg(0x11u, YJ_LINK_CTRL_WIDTH); /* RX_PW_P0 */
    rx_arm(yj_hop_channel(s_seed, s_armed_hop));
}

void yjr_link_unbind(void)
{
    if (!s_bound && !s_bind_active) {
        return;
    }
    yjr_cfg_t *cfg = yjr_flashcfg();
    bool changed = (cfg->bound != 0u);
    memset(cfg->addr, 0, sizeof cfg->addr);
    cfg->seed = 0u;
    cfg->bound = 0u;
    if (changed && !yjr_flashcfg_save()) {
        s_stat.cfg_fail++;
    }
    s_bound = false;
    s_bind_active = false;
    s_bind_pending = false;
    s_bind_state = YJ_LINK_BIND_IDLE;
    yjr_link_apply_cfg(); /* 清同步/failsafe，关闭 PWM 输出门控 */
}

bool yjr_bind_enter(void)
{
    static const uint8_t addr[5] = YJ_LINK_BIND_ADDR;
    yjr_nrf24_config(addr, YJ_LINK_BIND_CH); /* RX_PW_P0 已由 config 置为 YJ_LINK_CTRL_WIDTH */
    yjr_nrf24_mode_rx();
    s_bind_active = true;
    s_bind_state = YJ_LINK_BIND_RUNNING;
    s_bind_start_ms = yjr_ms_now();
    s_bind_pending = false;
    /* 绑定期不接受链路判定：避免进入 failsafe 输出预设 */
    s_link_enabled = false;
    s_failsafe_flag = false;
    s_failsafe_pending = false;
    s_stat.channel = YJ_LINK_BIND_CH;
    return true;
}

bool yjr_bind_active(void)
{
    return s_bind_active;
}

static bool bind_parse_frame(const uint8_t *buf, uint8_t len, yj_bind_frame_t *f)
{
    return yj_frame_type(buf, len) == YJ_TYPE_BIND && yj_bind_decode(buf, len, f);
}

/* 发送 ACCEPT；成功后调用方负责切回 PRX。超时取 1500µs：ACCEPT 需在 core 的应答窗内
 * 送达，800µs 在 250kbps 下偏紧（19B≈0.9ms 空中，1500µs 超时）。 */
static bool bind_send_accept(const yj_bind_frame_t *req)
{
    yj_bind_frame_t ack = {.msg = YJ_BIND_MSG_ACCEPT, .seed = req->seed, .txid = req->txid};
    memcpy(ack.addr, req->addr, sizeof ack.addr);
    uint8_t out[YJ_BIND_LEN];
    if (yj_bind_encode(out, sizeof(out), &ack) != YJ_BIND_LEN) {
        s_bind_state = YJ_LINK_BIND_ERROR;
        return false;
    }
    return yjr_nrf24_send(out, sizeof(out), 1500u);
}

static bool bind_pending_matches(const yj_bind_frame_t *f)
{
    return s_bind_pending && f->txid == s_pending_txid && f->seed == s_pending_seed &&
           memcmp(f->addr, s_pending_addr, sizeof s_pending_addr) == 0;
}

static bool bind_try_request(const yj_bind_frame_t *f, uint32_t now, bool *handled)
{
    *handled = false;
    if (f->msg != YJ_BIND_MSG_REQUEST || !yj_link_bind_params_valid(f->addr, f->seed, f->txid)) {
        return false;
    }
    bool same = bind_pending_matches(f);
    if (s_bind_pending && !same) {
        return false;
    }
    *handled = true;
    if (!same) {
        memcpy(s_pending_addr, f->addr, sizeof s_pending_addr);
        s_pending_seed = f->seed;
        s_pending_txid = f->txid;
        s_bind_pending = true;
    }
    s_pending_ms = now;
    s_bind_state = YJ_LINK_BIND_RUNNING;
    if (!bind_send_accept(f)) {
        yjr_nrf24_mode_rx();
        return false;
    }
    yjr_nrf24_mode_rx(); /* 留在绑定信道等 CONFIRM / 重发 REQUEST */
    return true;
}

static bool bind_try_confirm(const yj_bind_frame_t *f, bool *handled)
{
    *handled = false;
    if (f->msg != YJ_BIND_MSG_CONFIRM || !bind_pending_matches(f)) {
        return false;
    }
    *handled = true;
    yjr_cfg_t *cfg = yjr_flashcfg();
    uint8_t old_addr[5];
    uint32_t old_seed = cfg->seed;
    uint8_t old_bound = cfg->bound;
    memcpy(old_addr, cfg->addr, sizeof old_addr);

    memcpy(cfg->addr, s_pending_addr, sizeof cfg->addr);
    cfg->seed = s_pending_seed;
    cfg->bound = 1u;
    if (!yjr_flashcfg_save()) {
        /* 保存失败：恢复旧配置并报 ERROR；旧绑定仍可用 */
        s_stat.cfg_fail++;
        s_bind_state = YJ_LINK_BIND_ERROR;
        memcpy(cfg->addr, old_addr, sizeof old_addr);
        cfg->seed = old_seed;
        cfg->bound = old_bound;
        yjr_nrf24_mode_rx();
        return false;
    }
    s_bind_pending = false;
    s_bind_state = YJ_LINK_BIND_OK;
    s_bind_active = false;
    yjr_link_apply_cfg(); /* 应用新地址/seed，切回正常链路 */
    return true;
}

bool yjr_bind_poll(void)
{
    if (!s_bind_active) {
        return false;
    }

    uint32_t now = yjr_ms_now();
    /* 先取走负载再判超时：恰好命中的帧不应被超时检查吞掉 */
    uint8_t buf[YJ_BIND_LEN];
    yj_bind_frame_t f;
    bool got = yjr_nrf24_get_payload(buf, sizeof(buf)) && bind_parse_frame(buf, sizeof(buf), &f);

    if (s_bind_pending && (now - s_pending_ms) >= YJR_BIND_PENDING_TIMEOUT_MS) {
        s_bind_pending = false; /* 未等到 CONFIRM：丢弃 pending，继续监听 REQUEST */
    }

    if (got) {
        bool handled = false;
        if (f.msg == YJ_BIND_MSG_REQUEST && bind_try_request(&f, now, &handled)) {
            return true;
        }
        if (f.msg == YJ_BIND_MSG_CONFIRM && bind_try_confirm(&f, &handled)) {
            return true;
        }
        if (handled) {
            return false;
        }
    }

    /* 防止 PB11 误按长期停在绑定信道：超时回正常链路，沿用 flashcfg 现有绑定 */
    if ((now - s_bind_start_ms) >= YJR_BIND_TIMEOUT_MS) {
        s_bind_pending = false;
        s_bind_state = YJ_LINK_BIND_TIMEOUT;
        yjr_link_apply_cfg(); /* 内含 s_bind_active = false */
        return false;
    }
    return false;
}

void yjr_link_tick_1ms(void)
{
    /* ISR：只置标志；主循环负责应用预设与 LED（law：ISR 不阻塞不打印） */
    if (s_link_enabled && !s_failsafe_flag && (yjr_ms_now() - s_last_rx_ms) >= s_failsafe_ms) {
        s_failsafe_flag = true;
        s_failsafe_pending = true;
    }
}

bool yjr_link_failsafe_take(void)
{
    uint32_t primask = yjr_irq_save();
    bool pending = s_failsafe_pending;
    s_failsafe_pending = false;
    yjr_irq_restore(primask);
    return pending;
}

bool yjr_link_failsafe_active(void)
{
    return s_failsafe_flag;
}

bool yjr_link_up(void)
{
    return s_link_enabled && (yjr_ms_now() - s_last_rx_ms) < 1000u;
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

/* 有效下行帧（CTRL/CFG）：刷新超时基准、标记链路已建立、退出 failsafe。
 * 先写 last_rx 再清 flag：ISR 只会在超时（last_rx 旧）时置位，故清 pending 安全。 */
static void note_rx_frame(void)
{
    s_last_rx_ms = yjr_ms_now();
    s_link_enabled = true;
    s_failsafe_flag = false;
    s_failsafe_pending = false; /* 帧已恢复，丢弃尚未消费的进入事件 */
}

/* 有效控制帧：刷新帧状态并首次放行 PWM 输出。 */
static void on_control_rx(void)
{
    note_rx_frame();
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
    uint64_t t_rx = yjr_us_now();
    s_stat.rx_frames++;
    s_hop = f.hop;
    s_synced = true;
    s_stat.last_hop = f.hop;
    s_win_frames++;

    /* 先写齐 8 路再一次性使能输出，避免首帧只有部分通道生效 */
    for (unsigned i = 0; i < 8u; i++) {
        yjr_pwm_set(i + 1u, ch_to_us(f.ch[i]));
    }
    on_control_rx();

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
            s_stat.hb_bad++;
        }
    }
    s_frame_us = t_rx; /* 记录到达时刻作为绝对时间锚点，后续失步预测不累积误差 */
    s_sweep_idx = 0u;
    s_sweep_until_us = 0u;
    s_armed_hop = (uint8_t)(f.hop + 1u);
    rx_arm(yj_hop_channel(s_seed, s_armed_hop));
}

static void handle_cfg(const uint8_t *buf)
{
    yj_cfg_frame_t f;
    if (!yj_cfg_decode(buf, YJ_CFG_LEN, &f)) {
        s_stat.rx_bad++;
        return;
    }
    s_stat.rx_frames++;
    /* CFG 也是有效下行帧：刷新 failsafe 基准并退出 failsafe，但不放行 PWM（输出仍等控制帧） */
    note_rx_frame();

    /* 预设只从解码帧拷入 flashcfg 一份，再统一注入链路 */
    yjr_cfg_t *cfg = yjr_flashcfg();
    bool changed = memcmp(cfg->failsafe_us, f.us, sizeof cfg->failsafe_us) != 0;
    memcpy(cfg->failsafe_us, f.us, sizeof cfg->failsafe_us);
    yjr_link_set_failsafe(cfg->failsafe_us, cfg->failsafe_ms);
    bool wrote = yjr_flashcfg_save(); /* 内容未变时内部直接返回，不擦写 */
    if (!wrote && changed) {
        s_stat.cfg_fail++; /* 预设已变更但擦写失败 */
    }

    /* 擦写期间 Flash 取指停顿会丢 SysTick 拍、射频未布防：仅真正写入后强制重扫，
     * 收到下个控制帧即按 hop 重新对齐；内容未变或写入失败则保持当前同步状态 */
    if (wrote) {
        s_synced = false;
        s_sweep_idx = 0u;
        s_sweep_until_us = 0u;
    }
}

void yjr_link_poll(void)
{
    if (!s_bound) {
        return; /* 未绑定态不接收控制帧/不输出，只能通过 PB11 绑定 */
    }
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

    uint64_t now = yjr_us_now();

    /* 失步追帧：以最近一帧到达时刻为锚点，按绝对时间预测当前应守听的 hop。
     * 每拍从锚点直接计算，不逐拍累加，因此丢帧不会累积相位误差；收到新帧即重新锚定。 */
    if (s_synced) {
        uint64_t elapsed = now - s_frame_us;
        if (elapsed < YJR_RESYNC_MAX_US) {
            uint32_t n = 1u;
            if (elapsed >= YJR_MISS_GUARD_US) {
                n += (elapsed - YJR_MISS_GUARD_US) / YJR_FRAME_PERIOD_US;
            }
            uint8_t want = (uint8_t)(s_hop + (uint8_t)n);
            if (s_armed_hop != want) {
                s_armed_hop = want;
                rx_arm(yj_hop_channel(s_seed, s_armed_hop));
            }
            return;
        }
        s_synced = false;
        s_sweep_idx = 0u;
        s_sweep_until_us = 0u;
    }

    /* 失步重同步：未同步（CFG 保存后/超 400ms 无帧）时按物理信道 2..121 顺序全扫，
     * 避免通过 hop 哈希索引抽样时因碰撞漏掉部分信道。 */
    if (s_sweep_idx == 0u) {
        s_sweep_idx = 1u;
    }
    if (now < s_sweep_until_us) {
        return; /* 本信道窗口未到 */
    }
    uint8_t ch = (uint8_t)(YJ_HOP_BASE + ((s_sweep_idx - 1u) % YJ_HOP_COUNT));
    rx_arm(ch);
    s_sweep_until_us = now + YJR_SWEEP_DWELL_US;
    if (++s_sweep_idx > YJ_HOP_COUNT) {
        s_sweep_idx = 1u;
    }
}

void yjr_link_stat(yjr_link_stat_t *out)
{
    *out = s_stat;
    out->bind = s_bind_state;
}

/* 1s 窗口：上行 LQ（由主循环每秒调用一次）；原型用 1s 墙钟窗口近似；完整 yj_lq 滑窗用于 core 侧/P4 */
void yjr_link_tick_1s(uint32_t now_ms)
{
    (void)now_ms;
    uint32_t lq = (s_win_frames * 100u + 125u) / 250u; /* 四舍五入，与 yj_lq 一致 */
    s_stat.lq_up = (uint8_t)(lq > 100u ? 100u : lq);
    s_win_frames = 0u;
}
