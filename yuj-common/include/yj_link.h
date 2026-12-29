#pragma once

#include <stdbool.h>
#include <stdint.h>

/** 链路参数（双端共用；帧格式见 yj_protocol.h，契约见 docs/protocol.md） */

#define YJ_LINK_ADDR_LEN 5

#define YJ_LINK_BIND_CH   0                              /* 绑定期固定信道 */
#define YJ_LINK_BIND_ADDR {0x23, 0x59, 0x55, 0x4A, 0x23} /* "#YUJ#" */

#define YJ_LINK_CTRL_WIDTH 19 /* 12ch 控制帧（无 cmd） */
#define YJ_LINK_HB_WIDTH   5  /* 心跳帧 */

#define YJ_LINK_REPLY_GUARD_US 300 /* 从站应答前等待：主站切到 PRX 的保守延时（protocol §1 t≈0.5ms 窗口） */

/** 绑定状态（两端共享；统用于状态快照与 CLI 字段 bind，见 docs/ai-coding/law.md §1.6）。 */
typedef enum {
    YJ_LINK_BIND_IDLE = 0,    /* 未绑定：使用默认参数 */
    YJ_LINK_BIND_RUNNING = 1, /* 绑定中：交换地址/种子 */
    YJ_LINK_BIND_OK = 2,      /* 已绑定：本次成功或重启沿用 */
    YJ_LINK_BIND_TIMEOUT = 3, /* 最近一次绑定超时 */
    YJ_LINK_BIND_ERROR = 4,   /* 最近一次绑定失败（编码/射频/保存失败） */
} yj_link_bind_state_t;

/** 绑定随机参数来源（由平台注入，例如 core 用 esp_random）。 */
typedef uint32_t (*yj_link_rand_u32_fn)(void *ctx);

/** 绑定参数约束：5B addr 非全 0 且非 YJ_LINK_BIND_ADDR；seed、txid 非 0。 */
bool yj_link_bind_params_valid(const uint8_t addr[YJ_LINK_ADDR_LEN], uint32_t seed, uint32_t txid);

/** 按约束生成随机 addr/seed/txid（每项最多重试 16 次；极端随机源异常返回 false）。 */
bool yj_link_bind_params_generate(yj_link_rand_u32_fn rand_u32, void *ctx, uint8_t addr[YJ_LINK_ADDR_LEN],
                                  uint32_t *seed, uint32_t *txid);
