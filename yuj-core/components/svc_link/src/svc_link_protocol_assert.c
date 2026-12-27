#include "yj_link.h"
#include "yj_protocol.h"
#include "yuj_version.h"

/**
 * 协议版本双端同步。
 * yuj-common 的 YJ_PROTOCOL_VERSION 变更时，yuj-core 与 yuj-rx 必须同改并各自 bump 本值，
 * 否则构建期断言失败。
 */
#define YJC_EXPECTED_PROTOCOL_VERSION 2

_Static_assert(YJ_PROTOCOL_VERSION == YJC_EXPECTED_PROTOCOL_VERSION,
               "yuj-common YJ_PROTOCOL_VERSION 已变更：双端同改后再 bump core/rx 的期望值");

_Static_assert(YJ_LINK_ADDR_LEN == sizeof(((yj_bind_frame_t *)0)->addr),
               "YJ_LINK_ADDR_LEN 必须等于 yj_bind_frame_t.addr 长度");

_Static_assert(YJ_LINK_HB_WIDTH == YJ_HB_LEN, "LINK_HB_WIDTH 必须等于 YJ_HB_LEN");
_Static_assert(YJ_LINK_CTRL_WIDTH == YJ_CTRL_MIN_LEN, "LINK_CTRL_WIDTH 必须等于 YJ_CTRL_MIN_LEN（无 cmd）");
