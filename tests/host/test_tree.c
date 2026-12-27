#include "fusion.h"
#include "shared_config.h"
#include "test_util.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static feat_t make_feat_6(float t, float r, float s, float g, float fl, float h)
{
    feat_t f;

    memset(&f, 0, sizeof(f));
    f.n[F_T_D] = t;
    f.n[F_T_RATE] = r;
    f.n[F_SMOKE] = s;
    f.n[F_ECO2_D] = g;
    f.n[F_TVOC_D] = g;
    f.n[F_FLAME] = fl;
    f.n[F_HUM_D] = h;
    f.valid = (uint8_t)((1u << F_COUNT) - 1u);
    return f;
}

static fusion_in_t make_ambient_in(uint32_t t_ms)
{
    fusion_in_t in = {
        .t_ms = t_ms,
        .temp = 26.0f,
        .hum = 60.0f,
        .eco2 = 400.0f,
        .tvoc = 10.0f,
        .mq2_mv = 400.0f,
        .flame_mv = 3100.0f,
        .flags = 0u
    };
    return in;
}

static int test_tree_vtable_and_null_safety(void)
{
    infer_out_t out;
    feat_t amb = make_feat_6(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    float risk;

    TEST_ASSERT_STR_EQUAL("tree", INFER_TREE.name);
    TEST_ASSERT(INFER_TREE.reset != NULL, "INFER_TREE.reset must be non-NULL");
    TEST_ASSERT(INFER_TREE.infer != NULL, "INFER_TREE.infer must be non-NULL");

    INFER_TREE.reset(INFER_TREE.ctx);

    out.risk = 99.0f;
    out.fired = 0xFFu;
    risk = INFER_TREE.infer(INFER_TREE.ctx, NULL, &out);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, risk);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, out.risk);
    TEST_ASSERT_EQUAL_INT(0, (int)out.fired);

    risk = INFER_TREE.infer(INFER_TREE.ctx, &amb, NULL);
    TEST_ASSERT(isfinite(risk) && risk >= 0.0f && risk <= 100.0f,
                "out == NULL must return bounded finite risk");
    return 0;
}

static int test_tree_invalid_and_nan_channels(void)
{
    infer_out_t out;
    feat_t amb = make_feat_6(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    feat_t inv = make_feat_6(1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f);
    feat_t nan_f = make_feat_6(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    float amb_risk;
    float inv_risk;
    float nan_risk;

    amb_risk = INFER_TREE.infer(INFER_TREE.ctx, &amb, &out);

    inv.valid = 0u;
    inv_risk = INFER_TREE.infer(INFER_TREE.ctx, &inv, &out);
    TEST_ASSERT(isfinite(inv_risk) && inv_risk >= 0.0f && inv_risk <= 100.0f,
                "invalid channels risk must be bounded");
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, inv_risk, out.risk);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, amb_risk, inv_risk);

    nan_f.n[F_T_D] = (float)NAN;
    nan_f.n[F_SMOKE] = (float)INFINITY;
    nan_risk = INFER_TREE.infer(INFER_TREE.ctx, &nan_f, &out);
    TEST_ASSERT(isfinite(nan_risk) && nan_risk >= 0.0f && nan_risk <= 100.0f,
                "NaN/Inf channels must be zero-filled cleanly");
    return 0;
}

static int test_tree_ambient_vs_fire_ordering(void)
{
    infer_out_t out;
    feat_t amb = make_feat_6(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    feat_t fire = make_feat_6(1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f);
    float amb_risk;
    float fire_risk;

    amb_risk = INFER_TREE.infer(INFER_TREE.ctx, &amb, &out);
    TEST_ASSERT(amb_risk >= 0.0f && amb_risk < 50.0f,
                "ambient risk must remain below WARNING");

    fire_risk = INFER_TREE.infer(INFER_TREE.ctx, &fire, &out);
    TEST_ASSERT(fire_risk >= 50.0f && fire_risk <= 100.0f,
                "strong fire risk must reach >= WARNING");
    TEST_ASSERT(fire_risk > amb_risk, "fire risk must exceed ambient risk");
    TEST_ASSERT(out.fired != 0u, "fire vector must set voting tree bitmask");
    return 0;
}

static int test_tree_e2e_fusion_swap_and_hard_temp(void)
{
    fusion_t f;
    fusion_out_t out;
    uint32_t t_ms;

    fusion_init(&f, NULL, &INFER_TREE);
    for (t_ms = 0u; t_ms <= 120000u; t_ms += 2000u) {
        fusion_in_t in = make_ambient_in(t_ms);
        fusion_update(&f, &in, &out);
    }
    TEST_ASSERT(!out.warmup, "warmup cleared after 120 s");
    TEST_ASSERT_EQUAL_INT(ST_NORMAL, out.state);
    TEST_ASSERT(out.risk < 50.0f, "post-warmup ambient stays < 50");

    for (t_ms = 122000u; t_ms <= 140000u; t_ms += 2000u) {
        fusion_in_t in = {
            .t_ms = t_ms,
            .temp = 36.0f,
            .hum = 55.0f,
            .eco2 = 9000.0f,
            .tvoc = 15000.0f,
            .mq2_mv = 2200.0f,
            .flame_mv = 2800.0f,
            .flags = 0u
        };
        fusion_update(&f, &in, &out);
    }
    TEST_ASSERT(out.state >= ST_WARNING,
                "strong fire must escalate INFER_TREE pipeline to WARNING/FIRE");

    fusion_init(&f, NULL, &INFER_TREE);
    for (t_ms = 0u; t_ms <= 2000u; t_ms += 2000u) {
        fusion_in_t in = make_ambient_in(t_ms);
        in.temp = 66.0f;
        in.flags = NODE_FLAG_MQ2_WARM;
        fusion_update(&f, &in, &out);
    }
    TEST_ASSERT_EQUAL_INT(ST_FIRE, out.state);
    TEST_ASSERT((out.fired & FUSION_FIRED_HARD_TEMP) != 0u,
                "EN 54 hard temp guard must still override with INFER_TREE");
    return 0;
}

static int test_hybrid_blend_and_null_safety(void)
{
    infer_out_t out_hyb, out_fuzz, out_tree;
    feat_t f = make_feat_6(0.3f, 0.0f, 0.7f, 0.7f, 0.0f, 0.0f);
    float r_hyb, r_fuzz, r_tree, expected_blend;
    uint32_t expected_fired;

    TEST_ASSERT_STR_EQUAL("hybrid", INFER_HYBRID.name);
    TEST_ASSERT(INFER_HYBRID.reset != NULL, "INFER_HYBRID.reset must be non-NULL");
    TEST_ASSERT(INFER_HYBRID.infer != NULL, "INFER_HYBRID.infer must be non-NULL");
    INFER_HYBRID.reset(INFER_HYBRID.ctx);

    out_hyb.risk = 99.0f;
    out_hyb.fired = 0xFFu;
    r_hyb = INFER_HYBRID.infer(INFER_HYBRID.ctx, NULL, &out_hyb);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, r_hyb);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, out_hyb.risk);
    TEST_ASSERT_EQUAL_INT(0, (int)out_hyb.fired);

    /* Full 6 channels valid: 50/50 blend + packed bitmask. */
    r_fuzz = INFER_FUZZY.infer(INFER_FUZZY.ctx, &f, &out_fuzz);
    r_tree = INFER_TREE.infer(INFER_TREE.ctx, &f, &out_tree);
    r_hyb = INFER_HYBRID.infer(INFER_HYBRID.ctx, &f, &out_hyb);
    expected_blend = FUSION_HYBRID_TREE_WEIGHT * r_tree +
                     (1.0f - FUSION_HYBRID_TREE_WEIGHT) * r_fuzz;
    expected_fired = (out_fuzz.fired & FUSION_HYBRID_FUZZ_MASK) |
                     ((out_tree.fired & FUSION_HYBRID_TREE_MASK) << FUSION_HYBRID_TREE_SHIFT);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, expected_blend, r_hyb);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, expected_blend, out_hyb.risk);
    TEST_ASSERT(out_hyb.fired == expected_fired, "hybrid fired bitmask mismatch");

    /* Partial channel validity: unconditional parallel 50/50 blend (no fallback). */
    f.valid &= (uint8_t)(~(1u << F_FLAME));
    r_fuzz = INFER_FUZZY.infer(INFER_FUZZY.ctx, &f, &out_fuzz);
    r_tree = INFER_TREE.infer(INFER_TREE.ctx, &f, &out_tree);
    r_hyb = INFER_HYBRID.infer(INFER_HYBRID.ctx, &f, &out_hyb);
    expected_blend = FUSION_HYBRID_TREE_WEIGHT * r_tree +
                     (1.0f - FUSION_HYBRID_TREE_WEIGHT) * r_fuzz;
    expected_fired = (out_fuzz.fired & FUSION_HYBRID_FUZZ_MASK) |
                     ((out_tree.fired & FUSION_HYBRID_TREE_MASK) << FUSION_HYBRID_TREE_SHIFT);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, expected_blend, r_hyb);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, expected_blend, out_hyb.risk);
    TEST_ASSERT(out_hyb.fired == expected_fired,
                "hybrid fired bitmask must remain packed");
    return 0;
}

static int test_hybrid_e2e_fire_and_nuisance_rejection(void)
{
    fusion_t f;
    fusion_out_t out;
    uint32_t t_ms;

    fusion_init(&f, NULL, &INFER_HYBRID);
    for (t_ms = 0u; t_ms <= 120000u; t_ms += 2000u) {
        fusion_in_t in = make_ambient_in(t_ms);
        fusion_update(&f, &in, &out);
    }
    TEST_ASSERT(!out.warmup, "warmup cleared after 120 s");
    TEST_ASSERT_EQUAL_INT(ST_NORMAL, out.state);

    /* Extreme CCS811-only OOD spike (n_G=1.0, others=0): 75/25 blend must cap < WARNING (47.5 < 50). */
    for (t_ms = 122000u; t_ms <= 132000u; t_ms += 2000u) {
        fusion_in_t in = make_ambient_in(t_ms);
        in.temp = 26.2f;
        in.eco2 = 12000.0f;
        in.tvoc = 18000.0f;
        in.mq2_mv = 415.0f;
        fusion_update(&f, &in, &out);
        TEST_ASSERT(out.risk < 50.0f,
                    "75/25 hybrid must cap CCS811-only OOD spike below WARNING");
        TEST_ASSERT(out.state < ST_WARNING,
                    "hybrid must reject aerosol VOC spike below WARNING");
    }

    /* Strong fire: Hybrid must escalate >= ST_WARNING. */
    for (t_ms = 134000u; t_ms <= 152000u; t_ms += 2000u) {
        fusion_in_t in = {
            .t_ms = t_ms,
            .temp = 36.0f,
            .hum = 55.0f,
            .eco2 = 9000.0f,
            .tvoc = 15000.0f,
            .mq2_mv = 2200.0f,
            .flame_mv = 2800.0f,
            .flags = 0u
        };
        fusion_update(&f, &in, &out);
    }
    TEST_ASSERT(out.state >= ST_WARNING,
                "strong fire must escalate INFER_HYBRID to WARNING/FIRE");

    /* Hard temp override still fires during warmup. */
    fusion_init(&f, NULL, &INFER_HYBRID);
    for (t_ms = 0u; t_ms <= 2000u; t_ms += 2000u) {
        fusion_in_t in = make_ambient_in(t_ms);
        in.temp = 66.0f;
        in.flags = NODE_FLAG_MQ2_WARM;
        fusion_update(&f, &in, &out);
    }
    TEST_ASSERT_EQUAL_INT(ST_FIRE, out.state);
    TEST_ASSERT((out.fired & FUSION_FIRED_HARD_TEMP) != 0u,
                "EN 54 hard temp guard must still override with INFER_HYBRID");
    return 0;
}

int main(void)
{
    test_run("tree_vtable_and_null_safety", test_tree_vtable_and_null_safety);
    test_run("tree_invalid_and_nan_channels", test_tree_invalid_and_nan_channels);
    test_run("tree_ambient_vs_fire_ordering", test_tree_ambient_vs_fire_ordering);
    test_run("tree_e2e_fusion_swap_and_hard_temp",
             test_tree_e2e_fusion_swap_and_hard_temp);
    test_run("hybrid_blend_and_null_safety",
             test_hybrid_blend_and_null_safety);
    test_run("hybrid_e2e_fire_and_nuisance_rejection",
             test_hybrid_e2e_fire_and_nuisance_rejection);
    return test_summary();
}
