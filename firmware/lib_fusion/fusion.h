#ifndef FIRE_LIB_FUSION_H
#define FIRE_LIB_FUSION_H

/* Public 3-layer data fusion facade (DEV_CODING_PLAN.md §5.1).
 * Pure C99/C11, statically allocated, swap-friendly Layer 2 engine. */

#include <stdbool.h>
#include <stdint.h>

#include "fusion_decide.h"
#include "fusion_features.h"
#include "fusion_infer.h"
#include "fusion_params.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    fstate_t state;
    float    risk;         /* 0.0 .. 100.0 */
    feat_t   feat;         /* Exposed for CSV logging & ML training */
    bool     warmup;
    bool     insufficient;
    uint32_t fired;        /* Bitmask of triggered fuzzy rules / safety overrides */
} fusion_out_t;

typedef struct {
    fusion_params_t       params;
    feat_state_t          feat_st;
    decide_state_t        decide;
    const infer_engine_t *eng;
} fusion_t;

/* Initialize fusion pipeline; NULL params/eng select defaults & INFER_FUZZY. */
void     fusion_init(fusion_t *f, const fusion_params_t *p,
                     const infer_engine_t *eng);

/* Process one 2 s sensor report across Layers 1 -> 2 -> 3. */
void     fusion_update(fusion_t *f, const fusion_in_t *in, fusion_out_t *out);

/* Advance 1 s wall-clock supervision (FIRE latch clear timer). */
void     fusion_tick(fusion_t *f, uint32_t now_ms);

/* Return current decision state safely (ST_NORMAL if f is NULL). */
fstate_t fusion_state(const fusion_t *f);

#ifdef __cplusplus
}
#endif

#endif /* FIRE_LIB_FUSION_H */
