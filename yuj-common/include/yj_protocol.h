#pragma once

/**
 * 链路帧类型/字段/长度契约与编解码 API（位级契约见 docs/protocol.md §2，
 * 实现见 src/yj_frame.c）。纯 C11，零平台依赖。
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define YJ_CH_COUNT                                                                                                    \
    12 /* 生效通道数；当前帧仅承载 12ch（偏移 2–18），扩到 16ch 需新增帧类型/ bump 协议版本（protocol.md §2.1） */
#define YJ_CH_RAW_MIN  (-1000)
#define YJ_CH_RAW_MAX  1000
#define YJ_CMD_MAX_LEN 6

/* 首字节：高 4bit 帧类型 */
#define YJ_TYPE_CTRL     0x1
#define YJ_TYPE_TELEM_HB 0x2
#define YJ_TYPE_CFG      0x3
#define YJ_TYPE_BIND     0x4

/* 控制帧标志：首字节低 4bit */
#define YJ_CTRL_BATT_LOW    0x1
#define YJ_CTRL_BATT_CRIT   0x2
#define YJ_CTRL_INPUT_STALE 0x4

/* 心跳帧 flags（低 4bit）：v2/v3 全部预留，发送方须置 0，接收方忽略 */

#define YJ_CTRL_HDR_LEN 2
#define YJ_CTRL_CH_LEN  17                                 /* 12×11bit = 132bit → 17B */
#define YJ_CTRL_MIN_LEN (YJ_CTRL_HDR_LEN + YJ_CTRL_CH_LEN) /* 19 */
#define YJ_CTRL_MAX_LEN (YJ_CTRL_MIN_LEN + YJ_CMD_MAX_LEN) /* 25 */

typedef struct {
    uint8_t type;            /* YJ_TYPE_CTRL */
    uint8_t flags;           /* YJ_CTRL_* */
    uint8_t hop;             /* 8bit 跳频计数 */
    int16_t ch[YJ_CH_COUNT]; /* -1000..+1000 */
    uint8_t cmd_len;         /* 0..6 */
    uint8_t cmd[YJ_CMD_MAX_LEN];
} yj_ctrl_frame_t;

size_t yj_ctrl_encode(uint8_t *buf, size_t cap, const yj_ctrl_frame_t *f);
bool yj_ctrl_decode(const uint8_t *buf, size_t len, yj_ctrl_frame_t *f);

#define YJ_HB_LEN 5 /* 帧头 1B + 电压 2B + 上行 LQ 1B + hop echo 1B */

typedef struct {
    uint16_t batt_cv; /* 0.01V，840 = 8.40V */
    uint8_t flags;    /* 预留，发送方置 0 */
    uint8_t lq_up;    /* 0..100，接收机统计的上行 LQ */
    uint8_t hop_echo;
} yj_hb_frame_t;

size_t yj_hb_encode(uint8_t *buf, size_t cap, const yj_hb_frame_t *f);
bool yj_hb_decode(const uint8_t *buf, size_t len, yj_hb_frame_t *f);

/* CFG：failsafe 预设（12×11bit us 值，1000..2000µs），19B */
#define YJ_CFG_LEN YJ_CTRL_MIN_LEN

typedef struct {
    uint8_t seq;
    uint16_t us[YJ_CH_COUNT]; /* 1000..2000 */
} yj_cfg_frame_t;

size_t yj_cfg_encode(uint8_t *buf, size_t cap, const yj_cfg_frame_t *f);
bool yj_cfg_decode(const uint8_t *buf, size_t len, yj_cfg_frame_t *f);

/* BIND：msg 在高 4bit 类型之外的低 4bit；地址固定 5B（= YJ_LINK_ADDR_LEN，两端静态断言），19B 补零 */
#define YJ_BIND_LEN YJ_CTRL_MIN_LEN

#define YJ_BIND_MSG_REQUEST 1u
#define YJ_BIND_MSG_ACCEPT  2u
#define YJ_BIND_MSG_CONFIRM 3u /* v3：ACCEPT 后的确认帧，接收机收到才提交绑定 */

typedef struct {
    uint8_t msg;
    uint8_t addr[5]; /* 不在本文件 include yj_link.h */
    uint32_t seed;
    uint32_t txid; /* v3：本次绑定事务 ID，REQUEST/ACCEPT/CONFIRM 原样回传 */
} yj_bind_frame_t;

size_t yj_bind_encode(uint8_t *buf, size_t cap, const yj_bind_frame_t *f);
bool yj_bind_decode(const uint8_t *buf, size_t len, yj_bind_frame_t *f);

/* 返回已登记帧类型（1/2/3/4）；未知类型、空指针或空帧返回 0。新增帧类型须同步登记实现。 */
uint8_t yj_frame_type(const uint8_t *buf, size_t len);

#ifdef __cplusplus
}
#endif
