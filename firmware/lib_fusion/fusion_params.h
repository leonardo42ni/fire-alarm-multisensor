#ifndef FIRE_LIB_FUSION_PARAMS_H
#define FIRE_LIB_FUSION_PARAMS_H

/* Centralized tunable parameters for lib_fusion (DEV_CODING_PLAN.md §5).
 * Calibrated & frozen in M7b (S2-3) from 15 real sensor CSV runs in data/raw/:
 *   AMBIENT_01..02, LIGHT_01..02, HAIRDRYER_01..03, STEAM_01..03,
 *   SMOLDER_01..03, FLAME_01..02.
 * Hybrid blend locked to 75% Fuzzy / 25% RF (w=0.25 < 2/7 -> single-sensor
 * noise cap 0.25*100 + 0.75*30 = 47.5 < th_warning 50.0).
 *
 * Locked design rules (Stage 2):
 *  - Layer 2: rules referencing an invalid channel (valid bit = 0) yield w = 0;
 *    gas G is valid if at least F_ECO2_D or F_TVOC_D is valid.
 *  - Layer 3: raw T >= t_hard_c for t_hard_count reports overrides to ST_FIRE
 *    when temp is valid, even during warmup or insufficient state.
 *  - Layer 3: FIRE latch clear (risk < th_caution for latch_clear_ms) steps
 *    down gradually (ST_FIRE -> ST_WARNING, then N_DOWN & hysteresis). */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Layer 1 feature indices (feat_t.x[] / feat_t.n[]). */
enum {
    F_T_D = 0,
    F_T_RATE,
    F_HUM_D,
    F_SMOKE,
    F_ECO2_D,
    F_TVOC_D,
    F_FLAME,
    F_COUNT
};

/* Layer 1 filter and OLS buffer capacities. */
#define FUSION_MED3_LEN    3u
#define FUSION_MA3_LEN     3u
#define FUSION_MA5_LEN     5u
#define FUSION_OLS_BUF_LEN 64u

/* Layer 2 fuzzy linguistic input indices. */
enum {
    FUZZ_T = 0,
    FUZZ_R,
    FUZZ_S,
    FUZZ_G,
    FUZZ_F,
    FUZZ_H,
    FUZZ_COUNT
};

/* Linguistic terms used in Sugeno rule antecedents. */
typedef enum {
    TERM_ANY = 0,
    TERM_L,
    TERM_M,
    TERM_H,
    TERM_NL
} fuzz_term_t;

/* Zero-order Sugeno output singletons and rule constants. */
#define FUSION_OUT_SAFE        0.0f
#define FUSION_OUT_LOW         30.0f
#define FUSION_OUT_MED         60.0f
#define FUSION_OUT_HIGH        90.0f
#define FUSION_RULE_COUNT      15u
#define FUSION_FIRED_HARD_TEMP (1u << 31)

/* Hybrid engine (75% Fuzzy + 25% Random Forest) constants. */
#define FUSION_HYBRID_TREE_WEIGHT 0.25f
#define FUSION_HYBRID_RISK_MAX    100.0f
#define FUSION_HYBRID_FUZZ_MASK   0x0000FFFFu
#define FUSION_HYBRID_TREE_MASK   0x000000FFu
#define FUSION_HYBRID_TREE_SHIFT  16u

/* Trapezoidal membership function breakpoints (a <= b <= c <= d). */
typedef struct {
    float a, b, c, d;
} trapmf_t;

typedef struct {
    uint8_t terms[FUZZ_COUNT];
    float   consequent;
} fuzzy_rule_t;

typedef struct {
    /* Layer 1: Feature extraction & adaptive baseline */
    float    norm_lo[F_COUNT];
    float    norm_hi[F_COUNT];
    float    temp_ema_alpha;
    uint32_t ols_window_ms;
    uint32_t ols_min_span_ms;
    uint8_t  ols_min_samples;
    uint32_t base_init_ms;
    float    base_tau_s;
    float    base_dt_max_s;
    float    base_min_denom;
    bool     flame_ao_inverted;

    /* Layer 2: Zero-order Sugeno Fuzzy Engine */
    trapmf_t     mf_low;
    trapmf_t     mf_med;
    trapmf_t     mf_high;
    float        fuzzy_min_weight;
    fuzzy_rule_t rules[FUSION_RULE_COUNT];

    /* Layer 3: Decision supervisor */
    float    th_caution;
    float    th_warning;
    float    th_fire;
    float    hysteresis;
    uint8_t  n_up;
    uint8_t  n_down;
    uint32_t latch_clear_ms;
    float    t_hard_c;
    uint8_t  t_hard_count;
} fusion_params_t;

/* Compile-time initializer macro avoids unused static-const warnings across TUs. */
#define FUSION_PARAMS_DEFAULT                                                 \
    {                                                                         \
        /* norm_lo: T_D, T_RATE, HUM_D, SMOKE, ECO2_D, TVOC_D, FLAME */       \
        { 2.0f, 1.0f, 2.0f, 0.18f, 2000.0f, 2500.0f, 0.1f },                  \
        /* norm_hi: T_D, T_RATE, HUM_D, SMOKE, ECO2_D, TVOC_D, FLAME */       \
        { 20.0f, 10.0f, 8.5f, 0.42f, 8000.0f, 12500.0f, 0.5f },               \
        0.5f,    /* temp_ema_alpha */                                         \
        60000u,  /* ols_window_ms (60 s) */                                   \
        20000u,  /* ols_min_span_ms (20 s) */                                 \
        3u,      /* ols_min_samples */                                        \
        120000u, /* base_init_ms (120 s) */                                   \
        600.0f,  /* base_tau_s (600 s EMA) */                                 \
        60.0f,   /* base_dt_max_s */                                          \
        1.0f,    /* base_min_denom */                                         \
        false,   /* flame_ao_inverted */                                      \
        { 0.0f, 0.0f, 0.2f, 0.4f }, /* mf_low */                              \
        { 0.2f, 0.4f, 0.6f, 0.8f }, /* mf_med */                              \
        { 0.6f, 0.8f, 1.0f, 1.0f }, /* mf_high */                             \
        1e-3f,                      /* fuzzy_min_weight */                    \
        {                           /* 15 Sugeno rules: {T, R, S, G, F, H} */ \
            { { TERM_H,   TERM_ANY, TERM_ANY, TERM_ANY, TERM_H,   TERM_ANY }, FUSION_OUT_HIGH }, /* 1a */ \
            { { TERM_ANY, TERM_ANY, TERM_H,   TERM_ANY, TERM_H,   TERM_ANY }, FUSION_OUT_HIGH }, /* 1b */ \
            { { TERM_ANY, TERM_ANY, TERM_ANY, TERM_H,   TERM_H,   TERM_ANY }, FUSION_OUT_HIGH }, /* 1c */ \
            { { TERM_H,   TERM_H,   TERM_NL,  TERM_ANY, TERM_ANY, TERM_ANY }, FUSION_OUT_HIGH }, /* 2  */ \
            { { TERM_H,   TERM_H,   TERM_L,   TERM_L,   TERM_ANY, TERM_ANY }, FUSION_OUT_LOW  }, /* 2b */ \
            { { TERM_ANY, TERM_ANY, TERM_H,   TERM_H,   TERM_ANY, TERM_ANY }, FUSION_OUT_HIGH }, /* 3  */ \
            { { TERM_M,   TERM_ANY, TERM_H,   TERM_ANY, TERM_ANY, TERM_ANY }, FUSION_OUT_HIGH }, /* 4  */ \
            { { TERM_ANY, TERM_ANY, TERM_M,   TERM_NL,  TERM_ANY, TERM_ANY }, FUSION_OUT_MED  }, /* 5  */ \
            { { TERM_M,   TERM_M,   TERM_NL,  TERM_ANY, TERM_ANY, TERM_ANY }, FUSION_OUT_MED  }, /* 6  */ \
            { { TERM_H,   TERM_ANY, TERM_L,   TERM_L,   TERM_ANY, TERM_ANY }, FUSION_OUT_LOW  }, /* 7  */ \
            { { TERM_L,   TERM_ANY, TERM_H,   TERM_L,   TERM_ANY, TERM_ANY }, FUSION_OUT_LOW  }, /* 8  */ \
            { { TERM_L,   TERM_ANY, TERM_L,   TERM_H,   TERM_ANY, TERM_ANY }, FUSION_OUT_LOW  }, /* 9  */ \
            { { TERM_L,   TERM_ANY, TERM_L,   TERM_L,   TERM_H,   TERM_ANY }, FUSION_OUT_LOW  }, /* 10 */ \
            { { TERM_ANY, TERM_H,   TERM_L,   TERM_ANY, TERM_ANY, TERM_H   }, FUSION_OUT_SAFE }, /* 11 */ \
            { { TERM_L,   TERM_ANY, TERM_L,   TERM_L,   TERM_L,   TERM_ANY }, FUSION_OUT_SAFE }  /* 12 */ \
        },                                                                    \
        25.0f,  /* th_caution */                                              \
        50.0f,  /* th_warning */                                              \
        75.0f,  /* th_fire */                                                 \
        10.0f,  /* hysteresis */                                              \
        2u,     /* n_up */                                                    \
        5u,     /* n_down */                                                  \
        60000u, /* latch_clear_ms (60 s) */                                   \
        65.0f,  /* t_hard_c */                                                \
        2u      /* t_hard_count */                                            \
    }

#ifdef __cplusplus
}
#endif

#endif /* FIRE_LIB_FUSION_PARAMS_H */
