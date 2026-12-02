#include "fusion_features.h"
#include "shared_config.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define OLS_MS_TO_S        1e-3
#define OLS_S_PER_MIN      60.0
#define OLS_MIN_VAR_UU     1e-9
#define OLS_MIN_PTS        2u
#define MA_MIN_WIN         1u
#define MED3_TWO_SCALE     0.5f
#define BASE_MS_TO_S_F     1e-3f
#define BASE_MAX_FWD_DT_MS 0x7FFFFFFFu
#define NORM_MIN           0.0f
#define NORM_MAX           1.0f
#define FEAT_BIT(i)        ((uint8_t)(1u << (i)))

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

void base_reset(base_ch_t *b)
{
    if (b != NULL) { memset(b, 0, sizeof(*b)); }
}

bool base_update(base_ch_t *b, float x, uint32_t t_ms, bool allow_update,
                 const fusion_params_t *p)
{
    uint32_t dt_ms;
    float    dt_s;

    if (b == NULL || p == NULL || !isfinite(x)) {
        return (b != NULL) ? b->ready : false;
    }
    if (!b->ready) {
        if (!allow_update) { return false; }
        if (!b->init_started) { b->init_started = true; b->init_start_ms = t_ms; }
        b->init_sum += (double)x;
        b->init_count++;
        b->last_ms = t_ms;
        if ((uint32_t)(t_ms - b->init_start_ms) >= p->base_init_ms) {
            b->val = (float)(b->init_sum / (double)b->init_count);
            b->ready = true;
        }
        return b->ready;
    }

    /* Advance last_ms while frozen so unfreezing resumes with a normal dt step. */
    if (!allow_update) { b->last_ms = t_ms; return true; }
    dt_ms = (uint32_t)(t_ms - b->last_ms);
    b->last_ms = t_ms;
    if (dt_ms == 0u || dt_ms > BASE_MAX_FWD_DT_MS) { return true; }
    dt_s = (float)dt_ms * BASE_MS_TO_S_F;
    if (dt_s > p->base_dt_max_s) { dt_s = p->base_dt_max_s; }
    if (p->base_tau_s > 0.0f) {
        b->val += (1.0f - expf(-dt_s / p->base_tau_s)) * (x - b->val);
    }
    return true;
}

float norm_clamp(float x, float lo, float hi)
{
    float v;
    if (!isfinite(x) || !isfinite(lo) || !isfinite(hi) || hi <= lo) { return NORM_MIN; }
    v = (x - lo) / (hi - lo);
    if (v < NORM_MIN) { return NORM_MIN; }
    return (v > NORM_MAX) ? NORM_MAX : v;
}

void feat_init(feat_state_t *st)
{
    if (st == NULL) { return; }
    memset(st, 0, sizeof(*st));
    ma_reset(&st->eco2_ma, FUSION_MA3_LEN);
    ma_reset(&st->tvoc_ma, FUSION_MA3_LEN);
    ma_reset(&st->mq2_ma, FUSION_MA5_LEN);
    ma_reset(&st->flame_ma, FUSION_MA5_LEN);
}

static void feat_set(feat_t *out, int idx, float raw_x, const fusion_params_t *p)
{
    out->x[idx] = raw_x;
    out->n[idx] = norm_clamp(raw_x, p->norm_lo[idx], p->norm_hi[idx]);
    out->valid |= FEAT_BIT(idx);
}

static void feat_ma_ch(ma_t *ma, base_ch_t *base, float sample, uint32_t t_ms,
                       bool allow_base, bool is_ratio, float sign,
                       const fusion_params_t *p, int idx, feat_t *out)
{
    float filt = ma_push(ma, sample);

    if (!base_update(base, filt, t_ms, allow_base, p)) { return; }
    if (!is_ratio) {
        feat_set(out, idx, filt - base->val, p);
    } else if (fabsf(base->val) >= p->base_min_denom) {
        feat_set(out, idx, sign * ((filt - base->val) / base->val), p);
    }
}

void feat_update(feat_state_t *st, const fusion_params_t *p,
                 const fusion_in_t *in, bool allow_base_update,
                 feat_t *out, bool *warmup, bool *insufficient)
{
    bool gas_base_ready;
    bool temp_ok;
    bool gas_ok;

    if (out != NULL) { memset(out, 0, sizeof(*out)); }
    if (warmup != NULL) { *warmup = true; }
    if (insufficient != NULL) { *insufficient = true; }
    if (st == NULL || p == NULL || in == NULL || out == NULL) { return; }

    if ((in->flags & NODE_FLAG_SHT_FAIL) == 0u) {
        if (isfinite(in->temp)) {
            float t_med = med3_push(&st->t_med3, in->temp);
            float slope;
            st->t_ema = st->t_ema_init
                ? (st->t_ema + p->temp_ema_alpha * (t_med - st->t_ema)) : t_med;
            st->t_ema_init = true;
            ols_push(&st->t_ols, in->t_ms, t_med, p->ols_window_ms);
            if (base_update(&st->b_temp, st->t_ema, in->t_ms, allow_base_update, p)) {
                feat_set(out, F_T_D, st->t_ema - st->b_temp.val, p);
            }
            if (ols_slope_c_per_min(&st->t_ols, p->ols_min_samples,
                                    p->ols_min_span_ms, &slope)) {
                feat_set(out, F_T_RATE, slope, p);
            }
        }
        if (isfinite(in->hum) &&
            base_update(&st->b_hum, in->hum, in->t_ms, allow_base_update, p)) {
            float dh = in->hum - st->b_hum.val;
            feat_set(out, F_HUM_D, (dh > 0.0f) ? dh : 0.0f, p);
        }
    }

    if ((in->flags & (NODE_FLAG_MQ2_WARM | NODE_FLAG_ADC_FAULT)) == 0u &&
        isfinite(in->mq2_mv)) {
        feat_ma_ch(&st->mq2_ma, &st->b_mq2, in->mq2_mv, in->t_ms,
                   allow_base_update, true, 1.0f, p, F_SMOKE, out);
    }
    if ((in->flags & NODE_FLAG_GAS_BAD) == 0u) {
        if (isfinite(in->eco2)) {
            feat_ma_ch(&st->eco2_ma, &st->b_eco2, in->eco2, in->t_ms,
                       allow_base_update, false, 1.0f, p, F_ECO2_D, out);
        }
        if (isfinite(in->tvoc)) {
            feat_ma_ch(&st->tvoc_ma, &st->b_tvoc, in->tvoc, in->t_ms,
                       allow_base_update, false, 1.0f, p, F_TVOC_D, out);
        }
    }
    if ((in->flags & NODE_FLAG_ADC_FAULT) == 0u && isfinite(in->flame_mv)) {
        float fl_sign = p->flame_ao_inverted ? 1.0f : -1.0f;
        feat_ma_ch(&st->flame_ma, &st->b_flame, in->flame_mv, in->t_ms,
                   allow_base_update, true, fl_sign, p, F_FLAME, out);
    }
    if ((in->flags & NODE_FLAG_FLAME_DO) != 0u) {
        if ((out->valid & FEAT_BIT(F_FLAME)) == 0u) {
            out->x[F_FLAME] = p->norm_hi[F_FLAME];
        }
        out->n[F_FLAME] = NORM_MAX;
        out->valid |= FEAT_BIT(F_FLAME);
    }

    gas_base_ready = st->b_mq2.ready || st->b_eco2.ready || st->b_tvoc.ready;
    if (warmup != NULL) {
        *warmup = ((in->flags & (NODE_FLAG_MQ2_WARM | NODE_FLAG_GAS_BAD)) != 0u) ||
                  !st->b_temp.ready || !gas_base_ready;
    }
    temp_ok = (out->valid & FEAT_BIT(F_T_D)) != 0u;
    gas_ok = (out->valid & (FEAT_BIT(F_SMOKE) | FEAT_BIT(F_ECO2_D) |
                            FEAT_BIT(F_TVOC_D))) != 0u;
    if (insufficient != NULL) { *insufficient = !temp_ok || !gas_ok; }
}
