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

int main(void)
{
    int fails = 0;
    fails += test_ctrl_roundtrip();
    if (fails == 0) {
        printf("test_frame: PASS\n");
    }
    return fails == 0 ? 0 : 1;
}
