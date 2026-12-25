#include "yj_lq.h"

void yj_lq_reset(yj_lq_t *q)
{
    if (q == NULL) {
        return;
    }
    q->frames = 0;
    q->rx = 0;
    q->last_pct = 0;
}

void yj_lq_add(yj_lq_t *q, bool ok)
{
    if (q == NULL) {
        return;
    }
    q->frames++;
    if (ok) {
        q->rx++;
    }
    if (q->frames >= YJ_LQ_WINDOW) {
        q->last_pct = (uint8_t)((q->rx * 100u + YJ_LQ_WINDOW / 2) / YJ_LQ_WINDOW);
        q->frames = 0;
        q->rx = 0;
    }
}

uint8_t yj_lq_pct(const yj_lq_t *q)
{
    if (q == NULL) {
        return 0;
    }
    return q->last_pct;
}
