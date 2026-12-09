#include <stdio.h>

#include "yj_fhss.h"

static int test_range_and_determinism(void)
{
    for (unsigned h = 0; h <= 255; h++) {
        uint8_t c = yj_hop_channel(0x12345678u, (uint8_t)h);
        if (c < YJ_HOP_BASE || c >= YJ_HOP_BASE + YJ_HOP_COUNT) {
            fprintf(stderr, "FAIL hop %u → channel %u 越界\n", h, c);
            return 1;
        }
        if (yj_hop_channel(0x12345678u, (uint8_t)h) != c) {
            fprintf(stderr, "FAIL hop %u 非确定性\n", h);
            return 1;
        }
    }
    return 0;
}

static int test_seed_changes_sequence(void)
{
    int diff = 0;
    for (unsigned h = 0; h < 120; h++) {
        if (yj_hop_channel(1u, (uint8_t)h) != yj_hop_channel(2u, (uint8_t)h)) {
            diff++;
        }
    }
    if (diff < 60) {
        fprintf(stderr, "FAIL 换种子序列变化过小：%d/120\n", diff);
        return 1;
    }
    return 0;
}

int main(void)
{
    int fails = 0;
    fails += test_range_and_determinism();
    fails += test_seed_changes_sequence();
    if (fails == 0) {
        printf("test_fhss: PASS\n");
    }
    return fails == 0 ? 0 : 1;
}
