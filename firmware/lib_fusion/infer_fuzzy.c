#include "fusion_infer.h"

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#define FUZZ_ZERO        0.0f
#define FUZZ_ONE         1.0f
#define FUZZ_RISK_MAX    100.0f
#define FUZZ_BIT(i)      ((uint8_t)(1u << (i)))
#define FUZZ_RULE_BIT(i) ((uint32_t)1u << (i))

static bool feat_ch_valid(const feat_t *f, int ch)
{
    return ((f->valid & FUZZ_BIT(ch)) != 0u) && isfinite(f->n[ch]);
}

float fuzzy_trapmf(float x, const trapmf_t *mf)
{
    if (mf == NULL || !isfinite(x)) {
        return FUZZ_ZERO;
    }
    /* Check flat top first so shoulder endpoints (a == b or c == d) never divide by zero. */
    if (x >= mf->b && x <= mf->c) {
        return FUZZ_ONE;
    }
    if (x <= mf->a || x >= mf->d) {
        return FUZZ_ZERO;
    }
    if (x < mf->b) {
        return (x - mf->a) / (mf->b - mf->a);
    }
    return (mf->d - x) / (mf->d - mf->c);
}

void fuzzy_fuzzify_var(float x, const fusion_params_t *p, fuzz_mf_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (p == NULL) {
        return;
    }
    out->l = fuzzy_trapmf(x, &p->mf_low);
    out->m = fuzzy_trapmf(x, &p->mf_med);
    out->h = fuzzy_trapmf(x, &p->mf_high);
    out->nl = (out->m > out->h) ? out->m : out->h;
}

void fuzzy_build_inputs(const feat_t *f, float out_val[FUZZ_COUNT],
                        uint8_t *out_valid)
{
    static const struct {
        uint8_t dst;
        uint8_t src;
    } direct_map[] = {
        { FUZZ_T, F_T_D },
        { FUZZ_R, F_T_RATE },
        { FUZZ_S, F_SMOKE },
        { FUZZ_F, F_FLAME },
        { FUZZ_H, F_HUM_D }
    };
    uint8_t valid = 0u;
    size_t i;
    bool eco2_ok;
    bool tvoc_ok;

    if (out_val != NULL) {
        memset(out_val, 0, sizeof(float) * FUZZ_COUNT);
    }
    if (out_valid != NULL) {
        *out_valid = 0u;
    }
    if (f == NULL || out_val == NULL) {
        return;
    }

    for (i = 0; i < sizeof(direct_map) / sizeof(direct_map[0]); i++) {
        uint8_t src = direct_map[i].src;
        uint8_t dst = direct_map[i].dst;
        if (feat_ch_valid(f, (int)src)) {
            out_val[dst] = f->n[src];
            valid |= FUZZ_BIT(dst);
        }
    }

    eco2_ok = feat_ch_valid(f, F_ECO2_D);
    tvoc_ok = feat_ch_valid(f, F_TVOC_D);
    if (eco2_ok && tvoc_ok) {
        out_val[FUZZ_G] = (f->n[F_ECO2_D] >= f->n[F_TVOC_D])
                              ? f->n[F_ECO2_D]
                              : f->n[F_TVOC_D];
        valid |= FUZZ_BIT(FUZZ_G);
    } else if (eco2_ok) {
        out_val[FUZZ_G] = f->n[F_ECO2_D];
        valid |= FUZZ_BIT(FUZZ_G);
    } else if (tvoc_ok) {
        out_val[FUZZ_G] = f->n[F_TVOC_D];
        valid |= FUZZ_BIT(FUZZ_G);
    }

    if (out_valid != NULL) {
        *out_valid = valid;
    }
}

static float lookup_term(const fuzz_mf_t *mf, uint8_t term)
{
    switch (term) {
    case TERM_L:
        return mf->l;
    case TERM_M:
        return mf->m;
    case TERM_H:
        return mf->h;
    case TERM_NL:
        return mf->nl;
    default:
        return FUZZ_ZERO;
    }
}

static float eval_rule(const fuzzy_rule_t *rule,
                       const fuzz_mf_t mfs[FUZZ_COUNT],
                       uint8_t valid)
{
    float w = FUZZ_ONE;
    bool has_term = false;
    size_t k;

    for (k = 0; k < FUZZ_COUNT; k++) {
        uint8_t term = rule->terms[k];
        float mu;

        if (term == TERM_ANY) {
            continue;
        }
        has_term = true;
        if ((valid & FUZZ_BIT(k)) == 0u) {
            return FUZZ_ZERO;
        }
        mu = lookup_term(&mfs[k], term);
        if (mu < w) {
            w = mu;
        }
        if (w <= FUZZ_ZERO) {
            return FUZZ_ZERO;
        }
    }
    return has_term ? w : FUZZ_ZERO;
}

float fuzzy_infer(const fusion_params_t *p, const feat_t *f, infer_out_t *out)
{
    float vals[FUZZ_COUNT];
    fuzz_mf_t mfs[FUZZ_COUNT];
    uint8_t valid = 0u;
    float w_sum = FUZZ_ZERO;
    float wz_sum = FUZZ_ZERO;
    float risk = FUZZ_ZERO;
    uint32_t fired = 0u;
    size_t i;

    if (out != NULL) {
        out->risk = FUZZ_ZERO;
        out->fired = 0u;
    }
    if (p == NULL || f == NULL) {
        return FUZZ_ZERO;
    }

    fuzzy_build_inputs(f, vals, &valid);
    for (i = 0; i < FUZZ_COUNT; i++) {
        if ((valid & FUZZ_BIT(i)) != 0u) {
            fuzzy_fuzzify_var(vals[i], p, &mfs[i]);
        } else {
            memset(&mfs[i], 0, sizeof(mfs[i]));
        }
    }

    for (i = 0; i < FUSION_RULE_COUNT; i++) {
        float w = eval_rule(&p->rules[i], mfs, valid);
        if (w > FUZZ_ZERO) {
            w_sum += w;
            wz_sum += w * p->rules[i].consequent;
            fired |= FUZZ_RULE_BIT(i);
        }
    }

    if (w_sum >= p->fuzzy_min_weight) {
        risk = wz_sum / w_sum;
        if (risk < FUSION_OUT_SAFE) {
            risk = FUSION_OUT_SAFE;
        } else if (risk > FUZZ_RISK_MAX) {
            risk = FUZZ_RISK_MAX;
        }
    }

    if (out != NULL) {
        out->risk = risk;
        out->fired = fired;
    }
    return risk;
}

static const fusion_params_t k_default_params = FUSION_PARAMS_DEFAULT;

static void fuzzy_engine_reset(void *ctx)
{
    (void)ctx;
}

static float fuzzy_engine_infer(void *ctx, const feat_t *f, infer_out_t *out)
{
    const fusion_params_t *p =
        (ctx != NULL) ? (const fusion_params_t *)ctx : &k_default_params;
    return fuzzy_infer(p, f, out);
}

const infer_engine_t INFER_FUZZY = {
    "fuzzy",
    fuzzy_engine_reset,
    fuzzy_engine_infer,
    NULL
};
