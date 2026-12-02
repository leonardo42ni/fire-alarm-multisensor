#ifndef FIRE_LIB_FUSION_FEATURES_H
#define FIRE_LIB_FUSION_FEATURES_H

/* Layer 1: Feature extraction helpers and state (DEV_CODING_PLAN.md §5.2).
 * Pure C99/C11, no dynamic allocation or ESP-IDF dependencies. */

#include <stdbool.h>
#include <stdint.h>

#include "fusion_params.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float   x[F_COUNT]; /* Physical delta / rate units */
    float   n[F_COUNT]; /* Clamped normalized [0.0 .. 1.0] */
    uint8_t valid;      /* Bit i = 1 if feature i is valid */
} feat_t;

typedef struct {
    float   buf[FUSION_MED3_LEN];
    uint8_t idx;
    uint8_t count;
} med3_t;

typedef struct {
    float   buf[FUSION_MA5_LEN];
    uint8_t win;
    uint8_t idx;
    uint8_t count;
} ma_t;

typedef struct {
    uint32_t t_ms;
    float    val;
} ols_pt_t;

typedef struct {
    ols_pt_t buf[FUSION_OLS_BUF_LEN];
    uint8_t  head;
    uint8_t  count;
} ols_t;

typedef struct {
    uint32_t t_ms;
    float    temp, hum, eco2, tvoc, mq2_mv, flame_mv;
    uint16_t flags; /* NODE_FLAG_* */
} fusion_in_t;

typedef struct {
    double   init_sum;
    uint32_t init_start_ms;
    uint32_t last_ms;
    uint32_t init_count;
    float    val;
    bool     init_started;
    bool     ready;
} base_ch_t;

typedef struct {
    med3_t    t_med3;
    float     t_ema;
    bool      t_ema_init;
    ols_t     t_ols;
    ma_t      eco2_ma;
    ma_t      tvoc_ma;
    ma_t      mq2_ma;
    ma_t      flame_ma;
    base_ch_t b_temp;
    base_ch_t b_hum;
    base_ch_t b_mq2;
    base_ch_t b_eco2;
    base_ch_t b_tvoc;
    base_ch_t b_flame;
} feat_state_t;

/* 3-sample median filter for single-sample spike rejection. */
void  med3_reset(med3_t *m);
float med3_push(med3_t *m, float x);

/* Moving average filter (window clamped to 1 .. FUSION_MA5_LEN). */
void  ma_reset(ma_t *ma, uint8_t win);
float ma_push(ma_t *ma, float x);

/* Overflow-safe sliding-window OLS slope estimator (deg C / min). */
void  ols_reset(ols_t *ols);
void  ols_push(ols_t *ols, uint32_t t_ms, float val, uint32_t window_ms);
bool  ols_slope_c_per_min(const ols_t *ols, uint8_t min_samples,
                          uint32_t min_span_ms, float *out_slope);

/* Per-channel adaptive baseline (120 s init mean + slow EMA, frozen when !allow_update). */
void  base_reset(base_ch_t *b);
bool  base_update(base_ch_t *b, float x, uint32_t t_ms, bool allow_update,
                  const fusion_params_t *p);

/* Linear normalization clamped to [0.0 .. 1.0]. */
float norm_clamp(float x, float lo, float hi);

/* Layer 1 full pipeline: filter -> OLS -> adaptive baseline -> mask -> normalize. */
void  feat_init(feat_state_t *st);
void  feat_update(feat_state_t *st, const fusion_params_t *p,
                  const fusion_in_t *in, bool allow_base_update,
                  feat_t *out, bool *warmup, bool *insufficient);

#ifdef __cplusplus
}
#endif

#endif /* FIRE_LIB_FUSION_FEATURES_H */
