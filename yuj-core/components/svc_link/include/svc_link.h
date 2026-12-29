#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "yj_link.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 链路调度服务：主站 TDMA 4ms 节拍、failsafe、绑定状态机（契约见 docs/protocol.md）。
 * 调度任务优先级最高（yuj-core/law §1）。
 */

/** 绑定最多尝试轮数（每轮 = 一次完整 REQUEST/ACCEPT 循环，40 次 REQUEST ≈6s；轮间间隔 1s）。 */
#define YJC_LINK_BIND_ROUNDS 5u

/** 链路状态快照（yjc_link_status 原子拷贝，勿直接引用内部变量）。 */
typedef struct {
    uint32_t tx;               /* 已发送帧数（含 CFG） */
    uint32_t tx_bad;           /* 控制帧发送失败数 */
    uint32_t rx;               /* 已解码心跳帧数 */
    uint32_t up_bad;           /* 心跳异常计数：收到但解码失败的心跳帧数 */
    uint8_t lq_down;           /* 下行 LQ（上一完整 1s 窗口，0–100） */
    uint8_t lq_up;             /* 上行 LQ（心跳帧携带，0–100）；仅 live=1 时有效（断链后保留最后值） */
    uint8_t hop;               /* 本拍发送 hop（失步拍可能已被 echo 覆盖，仅诊断） */
    uint8_t channel;           /* 本拍实际使用的 nRF24 信道 */
    uint32_t echo_mismatch;    /* 诊断：正常为 0（rx 回传帧内 hop，主站恒等） */
    uint16_t batt_cv;          /* 接收机电压，0.01V */
    bool up;                   /* 链路是否在线：1s 内有有效心跳 */
    yj_link_bind_state_t bind; /* 绑定状态（共享枚举 yj_link_bind_state_t） */
    uint8_t bind_round;        /* 绑定进行中：当前轮次 1..YJC_LINK_BIND_ROUNDS；否则 0 */
    bool bind_pause;           /* 绑定轮间间隔（1s，不搜索；LED 显示蓝慢呼吸） */
} yjc_link_status_t;

/** 配置射频参数（依赖 yjc_radio_init 已完成）。 */
esp_err_t yjc_link_init(void);

/** 启动 4ms 链路调度任务（幂等）。 */
esp_err_t yjc_link_start(void);

/** 读取链路状态快照；out 非空。 */
esp_err_t yjc_link_status(yjc_link_status_t *out);

/**
 * 启动绑定流程（异步，状态见 yjc_link_status_t.bind / bind_round）：
 * 链路任务暂停控制帧，在绑定信道与接收机交换地址/跳频种子，成功后写入当前模型；
 * 单轮无应答自动重试（轮间 1s 间隔，`bind_pause`=true），最多 YJC_LINK_BIND_ROUNDS 轮，
 * 全部失败才置 TIMEOUT。
 * 接收机须处于绑定模式（PB11 长按）。
 */
esp_err_t yjc_link_bind_start(void);

#ifdef __cplusplus
}
#endif
