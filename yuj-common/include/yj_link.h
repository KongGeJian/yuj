#pragma once

/** 链路参数（双端共用；帧格式见 yj_protocol.h，契约见 docs/protocol.md） */

#define YJ_LINK_ADDR     {0x59, 0x4A, 0x6C, 0x3E, 0xA1}
#define YJ_LINK_ADDR_LEN 5

#define YJ_LINK_BIND_CH   0                              /* 绑定期固定信道 */
#define YJ_LINK_BIND_ADDR {0x59, 0x42, 0x4E, 0x44, 0x21} /* "YBND!" */

#define YJ_LINK_CH_DEFAULT 76 /* 保留：出厂/调试默认信道（当前正常路径用绑定 seed 的 hop0） */

#define YJ_LINK_CTRL_WIDTH 19 /* 12ch 控制帧（无 cmd） */
#define YJ_LINK_HB_WIDTH   5  /* 心跳帧 */

#define YJ_LINK_REPLY_GUARD_US 300 /* 从站应答前等待：主站切到 PRX 的保守延时（protocol §1 t≈0.5ms 窗口） */

#define YJ_LINK_SEED_DEFAULT 0xA5A55A5Au /* 出厂默认跳频种子；绑定成功后两端交换的新种子覆盖 */
