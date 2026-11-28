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

#ifdef __cplusplus
}
#endif

#endif /* FIRE_LIB_FUSION_FEATURES_H */
