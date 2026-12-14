#ifndef FIRE_LIB_FUSION_INFER_H
#define FIRE_LIB_FUSION_INFER_H

/* Layer 2: Pluggable inference engine interface & Sugeno fuzzy helpers
 * (DEV_CODING_PLAN.md §5.3). Pure C99/C11, no dynamic allocation. */

#include <stdint.h>

#include "fusion_features.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float    risk;  /* 0.0 .. 100.0 */
    uint32_t fired; /* Bitmask of rules with firing strength > 0 */
} infer_out_t;

typedef struct infer_engine {
    const char *name;
    void  (*reset)(void *ctx);
    float (*infer)(void *ctx, const feat_t *f, infer_out_t *out);
    void  *ctx;
} infer_engine_t;

/* Membership degrees for one normalized linguistic input. */
typedef struct {
    float l;  /* mu_L(x) */
    float m;  /* mu_M(x) */
    float h;  /* mu_H(x) */
    float nl; /* mu_NL(x) = max(mu_M(x), mu_H(x)) */
} fuzz_mf_t;

/* Evaluate trapezoidal membership function (Farhan & Daghal 2024, p. 429). */
float fuzzy_trapmf(float x, const trapmf_t *mf);

/* Fuzzify one normalized variable x into L, M, H, and NL degrees. */
void  fuzzy_fuzzify_var(float x, const fusion_params_t *p, fuzz_mf_t *out);

/* Build 6 fuzzy linguistic inputs {T, R, S, G, F, H} and 6-bit validity mask. */
void  fuzzy_build_inputs(const feat_t *f, float out_val[FUZZ_COUNT],
                         uint8_t *out_valid);

/* Run 15-rule zero-order Sugeno inference & weighted-average defuzzification. */
float fuzzy_infer(const fusion_params_t *p, const feat_t *f, infer_out_t *out);

/* Default pluggable Layer 2 fuzzy engine (DEV_CODING_PLAN.md §5.3). */
extern const infer_engine_t INFER_FUZZY;

/* Pluggable Layer 2 Lightweight Random Forest engine (S2-4). */
extern const infer_engine_t INFER_TREE;

/* Pluggable Layer 2 Hybrid engine (Fuzzy + Random Forest). */
extern const infer_engine_t INFER_HYBRID;

#ifdef __cplusplus
}
#endif

#endif /* FIRE_LIB_FUSION_INFER_H */
