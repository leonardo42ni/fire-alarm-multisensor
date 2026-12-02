#include "fusion_decide.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define DECIDE_ZERO_F        0.0f
#define DECIDE_MIN_CNT       1u
#define DECIDE_MAX_FWD_DT_MS 0x7FFFFFFFu

static fstate_t risk_to_level(float risk, const fusion_params_t *p)
{
    if (!isfinite(risk)) {
        risk = DECIDE_ZERO_F;
    }
    if (risk >= p->th_fire) {
        return ST_FIRE;
    }
    if (risk >= p->th_warning) {
        return ST_WARNING;
    }
    if (risk >= p->th_caution) {
        return ST_CAUTION;
    }
    return ST_NORMAL;
}

static float deesc_threshold(fstate_t state, const fusion_params_t *p)
{
    switch (state) {
    case ST_CAUTION:
        return p->th_caution - p->hysteresis;
    case ST_WARNING:
        return p->th_warning - p->hysteresis;
    default:
        return DECIDE_ZERO_F;
    }
}

static void check_latch_clear(decide_state_t *st, const fusion_params_t *p,
                              uint32_t now_ms)
{
    uint32_t elapsed;

    if (st->state != ST_FIRE || !st->latch_active) {
        return;
    }
    elapsed = (uint32_t)(now_ms - st->latch_start_ms);
    /* Guard unsigned wraparound against backward timestamp jitter. */
    if (elapsed <= DECIDE_MAX_FWD_DT_MS && elapsed >= p->latch_clear_ms) {
        st->state = ST_WARNING;
        st->latch_active = false;
        st->up_cnt = 0u;
        st->down_cnt = 0u;
    }
}

static fstate_t fire_latch_step(decide_state_t *st, const fusion_params_t *p,
                                uint32_t t_ms, float risk)
{
    st->up_cnt = 0u;
    st->down_cnt = 0u;
    if (risk < p->th_caution) {
        if (!st->latch_active) {
            st->latch_active = true;
            st->latch_start_ms = t_ms;
        }
        check_latch_clear(st, p, t_ms);
    } else {
        st->latch_active = false;
    }
    return st->state;
}

void decide_init(decide_state_t *st)
{
    if (st != NULL) {
        memset(st, 0, sizeof(*st));
    }
}

fstate_t decide_tick(decide_state_t *st, const fusion_params_t *p,
                     uint32_t now_ms)
{
    if (st == NULL) {
        return ST_NORMAL;
    }
    if (p == NULL) {
        return st->state;
    }
    check_latch_clear(st, p, now_ms);
    return st->state;
}

fstate_t decide_update(decide_state_t *st, const fusion_params_t *p,
                       uint32_t t_ms, float risk, float raw_temp,
                       bool temp_valid, bool warmup, bool insufficient,
                       uint32_t *fired)
{
    fstate_t target;
    uint8_t n_up;
    uint8_t n_down;

    if (st == NULL) {
        return ST_NORMAL;
    }
    if (p == NULL) {
        return st->state;
    }
    if (!isfinite(risk)) {
        risk = DECIDE_ZERO_F;
    }

    /* EN 54-5 Class A1 safety net overrides warmup, insufficient, and latch. */
    if (temp_valid && isfinite(raw_temp) && raw_temp >= p->t_hard_c) {
        if (st->hard_cnt < p->t_hard_count) {
            st->hard_cnt++;
        }
    } else {
        st->hard_cnt = 0u;
    }
    if (p->t_hard_count > 0u && st->hard_cnt >= p->t_hard_count) {
        st->state = ST_FIRE;
        st->up_cnt = 0u;
        st->down_cnt = 0u;
        st->up_min_target = ST_NORMAL;
        st->latch_active = false;
        if (fired != NULL) {
            *fired |= FUSION_FIRED_HARD_TEMP;
        }
        return ST_FIRE;
    }

    if (insufficient) {
        st->up_cnt = 0u;
        st->down_cnt = 0u;
        st->latch_active = false;
        return st->state;
    }

    if (warmup) {
        if (st->state == ST_FIRE) {
            return fire_latch_step(st, p, t_ms, risk);
        }
        st->up_cnt = 0u;
        st->down_cnt = 0u;
        st->state = ST_NORMAL;
        st->latch_active = false;
        return ST_NORMAL;
    }

    if (st->state == ST_FIRE) {
        return fire_latch_step(st, p, t_ms, risk);
    }

    target = risk_to_level(risk, p);
    n_up = (p->n_up > 0u) ? p->n_up : DECIDE_MIN_CNT;
    n_down = (p->n_down > 0u) ? p->n_down : DECIDE_MIN_CNT;

    if (target > st->state) {
        st->down_cnt = 0u;
        if (st->up_cnt == 0u) {
            st->up_cnt = 1u;
            st->up_min_target = target;
        } else {
            st->up_cnt++;
            if (target < st->up_min_target) {
                st->up_min_target = target;
            }
        }
        if (st->up_cnt >= n_up) {
            st->state = st->up_min_target;
            if (st->state == ST_FIRE) {
                st->up_cnt = 0u;
                st->latch_active = false;
            } else if (target > st->state) {
                /* Carry over current higher sample to require sustained high level. */
                st->up_cnt = 1u;
                st->up_min_target = target;
            } else {
                st->up_cnt = 0u;
            }
        }
        return st->state;
    }

    st->up_cnt = 0u;
    if (st->state > ST_NORMAL && risk < deesc_threshold(st->state, p)) {
        st->down_cnt++;
        if (st->down_cnt >= n_down) {
            st->state = (fstate_t)((int)st->state - 1);
            st->down_cnt = 0u;
        }
    } else {
        st->down_cnt = 0u;
    }
    return st->state;
}
