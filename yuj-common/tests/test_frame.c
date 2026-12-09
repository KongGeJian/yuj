#include <stdio.h>
#include <string.h>

#include "yj_protocol.h"

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            return 1;                                                        \
        }                                                                    \
    } while (0)

static int test_ctrl_roundtrip(void)
{
    yj_ctrl_frame_t in;
    memset(&in, 0, sizeof(in));
    in.type = YJ_TYPE_CTRL;
    in.flags = YJ_CTRL_BATT_LOW;
    in.hop = 42;
    for (unsigned i = 0; i < YJ_CH_COUNT; i++) {
        in.ch[i] = (int16_t)(-1000 + (int)2000 * (int)i / (YJ_CH_COUNT - 1));
    }

    uint8_t buf[32];
    size_t n = yj_ctrl_encode(buf, sizeof(buf), &in);
    CHECK(n == YJ_CTRL_MIN_LEN);
    CHECK(buf[0] == (uint8_t)((YJ_TYPE_CTRL << 4) | YJ_CTRL_BATT_LOW));
    CHECK(buf[1] == 42);

    yj_ctrl_frame_t out;
    memset(&out, 0xFF, sizeof(out));
    CHECK(yj_ctrl_decode(buf, n, &out));
    CHECK(out.type == in.type);
    CHECK(out.flags == in.flags);
    CHECK(out.hop == in.hop);
    CHECK(out.cmd_len == 0);
    for (unsigned i = 0; i < YJ_CH_COUNT; i++) {
        CHECK(out.ch[i] == in.ch[i]);
    }
    return 0;
}

static int test_ctrl_cmd_roundtrip(void)
{
    yj_ctrl_frame_t in;
    memset(&in, 0, sizeof(in));
    in.type = YJ_TYPE_CTRL;
    in.flags = YJ_CTRL_BATT_CRIT;
    in.hop = 200;
    in.cmd_len = 6;
    for (uint8_t i = 0; i < 6; i++) {
        in.cmd[i] = (uint8_t)(0xA0 + i);
    }

    uint8_t buf[32];
    size_t n = yj_ctrl_encode(buf, sizeof(buf), &in);
    CHECK(n == YJ_CTRL_MAX_LEN);

    yj_ctrl_frame_t out;
    memset(&out, 0, sizeof(out));
    CHECK(yj_ctrl_decode(buf, n, &out));
    CHECK(out.cmd_len == 6);
    CHECK(memcmp(out.cmd, in.cmd, 6) == 0);
    return 0;
}

static int test_ctrl_clamp(void)
{
    yj_ctrl_frame_t in;
    memset(&in, 0, sizeof(in));
    in.type = YJ_TYPE_CTRL;
    in.ch[0] = -3000;
    in.ch[1] = 3000;

    uint8_t buf[32];
    size_t n = yj_ctrl_encode(buf, sizeof(buf), &in);
    CHECK(n == YJ_CTRL_MIN_LEN);

    yj_ctrl_frame_t out;
    CHECK(yj_ctrl_decode(buf, n, &out));
    CHECK(out.ch[0] == YJ_CH_RAW_MIN);
    CHECK(out.ch[1] == YJ_CH_RAW_MAX);
    return 0;
}

static int test_ctrl_reject(void)
{
    yj_ctrl_frame_t in;
    memset(&in, 0, sizeof(in));
    in.type = YJ_TYPE_CTRL;

    uint8_t buf[32];
    size_t n = yj_ctrl_encode(buf, sizeof(buf), &in);
    CHECK(n == YJ_CTRL_MIN_LEN);

    yj_ctrl_frame_t out;
    CHECK(!yj_ctrl_decode(buf, n - 1, &out));               /* 短帧 */
    CHECK(!yj_ctrl_decode(buf, YJ_CTRL_MAX_LEN + 1, &out)); /* 超长 */

    uint8_t bad[32];
    memcpy(bad, buf, n);
    bad[0] = (uint8_t)(YJ_TYPE_TELEM_HB << 4);              /* 类型不符 */
    CHECK(!yj_ctrl_decode(bad, n, &out));

    memcpy(bad, buf, n);
    bad[2] = 0xFF;                                          /* CH0 raw=2047 越界 */
    bad[3] |= 0x07;
    CHECK(!yj_ctrl_decode(bad, n, &out));

    uint8_t tiny[8];
    CHECK(yj_ctrl_encode(tiny, sizeof(tiny), &in) == 0);    /* 容量不足 */
    return 0;
}

static int test_ctrl_encode_validation(void)
{
    yj_ctrl_frame_t in;
    memset(&in, 0, sizeof(in)); /* type=0，未显式设置 */

    uint8_t buf[32];
    CHECK(yj_ctrl_encode(buf, sizeof(buf), &in) == 0); /* 非控制帧类型 */

    in.type = YJ_TYPE_CTRL;
    in.cmd_len = 7; /* 超过 YJ_CMD_MAX_LEN */
    CHECK(yj_ctrl_encode(buf, sizeof(buf), &in) == 0);

    in.cmd_len = 0;
    CHECK(yj_ctrl_encode(buf, YJ_CTRL_MIN_LEN, &in) == YJ_CTRL_MIN_LEN); /* 容量恰好 */

    in.cmd_len = YJ_CMD_MAX_LEN;
    CHECK(yj_ctrl_encode(buf, YJ_CTRL_MAX_LEN, &in) == YJ_CTRL_MAX_LEN); /* 容量恰好 */
    return 0;
}

static int test_hb_roundtrip(void)
{
    yj_hb_frame_t in = {.batt_cv = 840, .flags = YJ_HB_FAILSAFE, .lq_up = 98, .hop_echo = 7};
    uint8_t buf[32];
    size_t n = yj_hb_encode(buf, sizeof(buf), &in);
    CHECK(n == YJ_HB_LEN);
    CHECK(buf[0] == (uint8_t)((YJ_TYPE_TELEM_HB << 4) | YJ_HB_FAILSAFE));
    CHECK(buf[1] == (uint8_t)(840 & 0xFF));
    CHECK(buf[2] == (uint8_t)(840 >> 8));

    yj_hb_frame_t out;
    memset(&out, 0, sizeof(out));
    CHECK(yj_hb_decode(buf, n, &out));
    CHECK(out.batt_cv == 840);
    CHECK(out.flags == YJ_HB_FAILSAFE);
    CHECK(out.lq_up == 98);
    CHECK(out.hop_echo == 7);

    CHECK(!yj_hb_decode(buf, n - 1, &out));
    uint8_t bad[8];
    memcpy(bad, buf, n);
    bad[0] = (uint8_t)(YJ_TYPE_CTRL << 4);
    CHECK(!yj_hb_decode(bad, n, &out));
    return 0;
}

static int test_hb_bounds(void)
{
    yj_hb_frame_t in = {.batt_cv = 840, .flags = 0, .lq_up = 50, .hop_echo = 1};

    uint8_t tiny[4];
    CHECK(yj_hb_encode(tiny, sizeof(tiny), &in) == 0);    /* 容量不足（4 < 5） */

    uint8_t buf[32];
    size_t n = yj_hb_encode(buf, sizeof(buf), &in);
    CHECK(n == YJ_HB_LEN);

    yj_hb_frame_t out;
    CHECK(!yj_hb_decode(buf, n + 1, &out));               /* 超长 */

    yj_hb_frame_t zero = {.batt_cv = 0, .flags = 0, .lq_up = 0, .hop_echo = 0};
    CHECK(yj_hb_encode(buf, sizeof(buf), &zero) == YJ_HB_LEN);
    memset(&out, 0xFF, sizeof(out));
    CHECK(yj_hb_decode(buf, YJ_HB_LEN, &out));
    CHECK(out.batt_cv == 0);
    CHECK(out.lq_up == 0);

    yj_hb_frame_t max = {.batt_cv = 65535, .flags = 0x0F, .lq_up = 100, .hop_echo = 0xFF};
    CHECK(yj_hb_encode(buf, sizeof(buf), &max) == YJ_HB_LEN);
    memset(&out, 0, sizeof(out));
    CHECK(yj_hb_decode(buf, YJ_HB_LEN, &out));
    CHECK(out.batt_cv == 65535);
    CHECK(out.lq_up == 100);
    CHECK(out.flags == 0x0F);
    CHECK(out.hop_echo == 0xFF);
    return 0;
}

int main(void)
{
    int fails = 0;
    fails += test_ctrl_roundtrip();
    fails += test_ctrl_cmd_roundtrip();
    fails += test_ctrl_clamp();
    fails += test_ctrl_reject();
    fails += test_ctrl_encode_validation();
    fails += test_hb_roundtrip();
    fails += test_hb_bounds();
    if (fails == 0) {
        printf("test_frame: PASS\n");
    }
    return fails == 0 ? 0 : 1;
}
