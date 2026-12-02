#include "fusion.h"
#include "shared_config.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define FUSION_ZERO_F 0.0f

static void *engine_ctx(const fusion_t *f)
{
    /* Forward caller's fusion_params_t when using INFER_FUZZY with default NULL ctx. */
    if (f->eng == &INFER_FUZZY && f->eng->ctx == NULL) {
        return (void *)&f->params;
    }
    return f->eng->ctx;
}

void fusion_init(fusion_t *f, const fusion_params_t *p,
                 const infer_engine_t *eng)
{
    static const fusion_params_t k_default_params = FUSION_PARAMS_DEFAULT;

    if (f == NULL) {
        return;
    }
    memset(f, 0, sizeof(*f));
    f->params = (p != NULL) ? *p : k_default_params;
    f->eng = (eng != NULL) ? eng : &INFER_FUZZY;

    feat_init(&f->feat_st);
    decide_init(&f->decide);
    if (f->eng->reset != NULL) {
        f->eng->reset(engine_ctx(f));
    }
}

void fusion_update(fusion_t *f, const fusion_in_t *in, fusion_out_t *out)
{
    bool        allow_base;
    feat_t      feat;
    bool        warmup = true;
    bool        insufficient = true;
    infer_out_t io = { FUSION_ZERO_F, 0u };
    bool        temp_valid;
    fstate_t    st;

    if (out != NULL) {
        memset(out, 0, sizeof(*out));
    }
    if (f == NULL || in == NULL) {
        if (f != NULL && out != NULL) {
            out->state = f->decide.state;
        }
        return;
    }

    /* Layer 3 -> Layer 1 feedback: freeze adaptive baselines whenever elevated. */
    allow_base = (f->decide.state == ST_NORMAL);
    feat_update(&f->feat_st, &f->params, in, allow_base,
                &feat, &warmup, &insufficient);

    if (!warmup && !insufficient && f->eng != NULL && f->eng->infer != NULL) {
        float r = f->eng->infer(engine_ctx(f), &feat, &io);
        io.risk = isfinite(r) ? r : FUSION_ZERO_F;
    }

    /* Raw SHT31 temperature feeds Layer 3 hard safety net even during warmup. */
    temp_valid = ((in->flags & NODE_FLAG_SHT_FAIL) == 0u) && isfinite(in->temp);
    st = decide_update(&f->decide, &f->params, in->t_ms, io.risk,
                       in->temp, temp_valid, warmup, insufficient, &io.fired);

    if (out != NULL) {
        out->state = st;
        out->risk = io.risk;
        out->feat = feat;
        out->warmup = warmup;
        out->insufficient = insufficient;
        out->fired = io.fired;
    }
}

void fusion_tick(fusion_t *f, uint32_t now_ms)
{
    if (f != NULL) {
        decide_tick(&f->decide, &f->params, now_ms);
    }
}

fstate_t fusion_state(const fusion_t *f)
{
    return (f != NULL) ? f->decide.state : ST_NORMAL;
}
