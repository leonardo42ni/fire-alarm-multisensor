#ifndef FIRE_LIB_FUSION_DECIDE_H
#define FIRE_LIB_FUSION_DECIDE_H

/* Layer 3: Engine-agnostic Decision Supervisor (DEV_CODING_PLAN.md §5.4).
 * Pure C99/C11, no dynamic allocation or ESP-IDF dependencies. */

#include <stdbool.h>
#include <stdint.h>

#include "fusion_params.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    ST_NORMAL = 0,
    ST_CAUTION,
    ST_WARNING,
    ST_FIRE
} fstate_t;

typedef struct {
    fstate_t state;
    fstate_t up_min_target;
    uint8_t  up_cnt;
    uint8_t  down_cnt;
    uint8_t  hard_cnt;
    bool     latch_active;
    uint32_t latch_start_ms;
} decide_state_t;

/* Reset decision supervisor state to ST_NORMAL. */
void     decide_init(decide_state_t *st);

/* Evaluate one report cycle (hysteresis, N_UP/N_DOWN, latch, EN 54 hard temp). */
fstate_t decide_update(decide_state_t *st, const fusion_params_t *p,
                       uint32_t t_ms, float risk, float raw_temp,
                       bool temp_valid, bool warmup, bool insufficient,
                       uint32_t *fired);

/* Advance 1 Hz wall-clock supervision (FIRE latch clear timer). */
fstate_t decide_tick(decide_state_t *st, const fusion_params_t *p,
                     uint32_t now_ms);

#ifdef __cplusplus
}
#endif

#endif /* FIRE_LIB_FUSION_DECIDE_H */
