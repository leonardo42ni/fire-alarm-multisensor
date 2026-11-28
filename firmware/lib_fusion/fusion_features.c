#include "fusion_features.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define OLS_MS_TO_S    1e-3
#define OLS_S_PER_MIN  60.0
#define OLS_MIN_VAR_UU 1e-9
#define OLS_MIN_PTS    2u
#define MA_MIN_WIN     1u
#define MED3_TWO_SCALE 0.5f

void med3_reset(med3_t *m)
{
    if (m != NULL) {
        memset(m, 0, sizeof(*m));
    }
}

float med3_push(med3_t *m, float x)
{
    float a, b, c, t;

    if (m == NULL) {
        return x;
    }
    m->buf[m->idx] = x;
    m->idx = (uint8_t)((m->idx + 1u) % FUSION_MED3_LEN);
    if (m->count < FUSION_MED3_LEN) {
        m->count++;
    }
    if (m->count == 1u) {
        return m->buf[0];
    }
    if (m->count == 2u) {
        return MED3_TWO_SCALE * (m->buf[0] + m->buf[1]);
    }
    a = m->buf[0];
    b = m->buf[1];
    c = m->buf[2];
    if (a > b) {
        t = a;
        a = b;
        b = t;
    }
    if (b > c) {
        b = c;
    }
    if (a > b) {
        b = a;
    }
    return b;
}

void ma_reset(ma_t *ma, uint8_t win)
{
    if (ma == NULL) {
        return;
    }
    memset(ma, 0, sizeof(*ma));
    if (win < MA_MIN_WIN) {
        win = MA_MIN_WIN;
    } else if (win > FUSION_MA5_LEN) {
        win = FUSION_MA5_LEN;
    }
    ma->win = win;
}

float ma_push(ma_t *ma, float x)
{
    float   sum = 0.0f;
    uint8_t i;

    if (ma == NULL || ma->win == 0u) {
        return x;
    }
    ma->buf[ma->idx] = x;
    ma->idx = (uint8_t)((ma->idx + 1u) % ma->win);
    if (ma->count < ma->win) {
        ma->count++;
    }
    /* Direct sum over active slots avoids cumulative float drift over 24/7 uptime. */
    for (i = 0u; i < ma->count; i++) {
        sum += ma->buf[i];
    }
    return sum / (float)ma->count;
}

void ols_reset(ols_t *ols)
{
    if (ols != NULL) {
        memset(ols, 0, sizeof(*ols));
    }
}

void ols_push(ols_t *ols, uint32_t t_ms, float val, uint32_t window_ms)
{
    uint8_t tail;

    if (ols == NULL || !isfinite(val)) {
        return;
    }
    while (ols->count > 0u && (uint32_t)(t_ms - ols->buf[ols->head].t_ms) > window_ms) {
        ols->head = (uint8_t)((ols->head + 1u) % FUSION_OLS_BUF_LEN);
        ols->count--;
    }
    if (ols->count == FUSION_OLS_BUF_LEN) {
        ols->head = (uint8_t)((ols->head + 1u) % FUSION_OLS_BUF_LEN);
        ols->count--;
    }
    tail = (uint8_t)((ols->head + ols->count) % FUSION_OLS_BUF_LEN);
    ols->buf[tail].t_ms = t_ms;
    ols->buf[tail].val = val;
    ols->count++;
}

bool ols_slope_c_per_min(const ols_t *ols, uint8_t min_samples,
                         uint32_t min_span_ms, float *out_slope)
{
    uint32_t t0;
    uint32_t span_ms;
    uint8_t  last;
    uint8_t  i;
    double   sum_u = 0.0;
    double   sum_y = 0.0;
    double   mean_u;
    double   mean_y;
    double   s_uu = 0.0;
    double   s_uy = 0.0;
    double   slope;

    if (out_slope != NULL) {
        *out_slope = 0.0f;
    }
    if (ols == NULL || out_slope == NULL) {
        return false;
    }
    if (ols->count < min_samples || ols->count < OLS_MIN_PTS) {
        return false;
    }
    t0 = ols->buf[ols->head].t_ms;
    last = (uint8_t)((ols->head + ols->count - 1u) % FUSION_OLS_BUF_LEN);
    span_ms = (uint32_t)(ols->buf[last].t_ms - t0);
    if (span_ms < min_span_ms) {
        return false;
    }

    for (i = 0u; i < ols->count; i++) {
        uint8_t idx = (uint8_t)((ols->head + i) % FUSION_OLS_BUF_LEN);
        double  u = (double)(uint32_t)(ols->buf[idx].t_ms - t0) * OLS_MS_TO_S;
        sum_u += u;
        sum_y += (double)ols->buf[idx].val;
    }
    mean_u = sum_u / (double)ols->count;
    mean_y = sum_y / (double)ols->count;

    for (i = 0u; i < ols->count; i++) {
        uint8_t idx = (uint8_t)((ols->head + i) % FUSION_OLS_BUF_LEN);
        double  du = (double)(uint32_t)(ols->buf[idx].t_ms - t0) * OLS_MS_TO_S - mean_u;
        double  dy = (double)ols->buf[idx].val - mean_y;
        s_uu += du * du;
        s_uy += du * dy;
    }
    if (s_uu <= OLS_MIN_VAR_UU) {
        return false;
    }
    slope = (s_uy / s_uu) * OLS_S_PER_MIN;
    if (!isfinite(slope)) {
        return false;
    }
    *out_slope = (float)slope;
    return true;
}
