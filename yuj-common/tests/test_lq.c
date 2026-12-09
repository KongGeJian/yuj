#include <stdio.h>

#include "yj_lq.h"

static int test_full_window(void)
{
    yj_lq_t q;
    yj_lq_reset(&q);
    if (yj_lq_pct(&q) != 0) {
        return 1;
    }
    for (int i = 0; i < YJ_LQ_WINDOW; i++) {
        yj_lq_add(&q, true);
    }
    if (yj_lq_pct(&q) != 100) {
        fprintf(stderr, "FAIL 全收 → %u\n", yj_lq_pct(&q));
        return 1;
    }
    for (int i = 0; i < YJ_LQ_WINDOW; i++) {
        yj_lq_add(&q, (i % 2) == 0);
    }
    if (yj_lq_pct(&q) != 50) {
        fprintf(stderr, "FAIL 半收 → %u\n", yj_lq_pct(&q));
        return 1;
    }
    for (int i = 0; i < YJ_LQ_WINDOW; i++) {
        yj_lq_add(&q, false);
    }
    if (yj_lq_pct(&q) != 0) {
        fprintf(stderr, "FAIL 全丢 → %u\n", yj_lq_pct(&q));
        return 1;
    }
    return 0;
}

static int test_partial_window_keeps_last(void)
{
    yj_lq_t q;
    yj_lq_reset(&q);
    for (int i = 0; i < YJ_LQ_WINDOW; i++) {
        yj_lq_add(&q, true);
    }
    for (int i = 0; i < 100; i++) {
        yj_lq_add(&q, false);
    }
    if (yj_lq_pct(&q) != 100) {
        fprintf(stderr, "FAIL 窗口未满提前结算\n");
        return 1;
    }
    return 0;
}

int main(void)
{
    int fails = 0;
    fails += test_full_window();
    fails += test_partial_window_keeps_last();
    if (fails == 0) {
        printf("test_lq: PASS\n");
    }
    return fails == 0 ? 0 : 1;
}
