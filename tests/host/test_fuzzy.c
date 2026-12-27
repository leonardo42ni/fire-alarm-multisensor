#include "fusion_infer.h"
#include "test_util.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

static int test_trapmf_shoulders_and_edges(void)
{
    static const struct {
        float x;
        float exp_l;
        float exp_m;
        float exp_h;
    } cases[] = {
        { -0.1f, 0.0f, 0.0f, 0.0f },
        {  0.0f, 1.0f, 0.0f, 0.0f },
        {  0.2f, 1.0f, 0.0f, 0.0f },
        {  0.3f, 0.5f, 0.5f, 0.0f },
        {  0.4f, 0.0f, 1.0f, 0.0f },
        {  0.5f, 0.0f, 1.0f, 0.0f },
        {  0.6f, 0.0f, 1.0f, 0.0f },
        {  0.7f, 0.0f, 0.5f, 0.5f },
        {  0.8f, 0.0f, 0.0f, 1.0f },
        {  1.0f, 0.0f, 0.0f, 1.0f },
        {  1.1f, 0.0f, 0.0f, 0.0f }
    };
    const fusion_params_t p = FUSION_PARAMS_DEFAULT;
    size_t i;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        TEST_ASSERT_FLOAT_WITHIN(1e-6f, cases[i].exp_l,
                                 fuzzy_trapmf(cases[i].x, &p.mf_low));
        TEST_ASSERT_FLOAT_WITHIN(1e-6f, cases[i].exp_m,
                                 fuzzy_trapmf(cases[i].x, &p.mf_med));
        TEST_ASSERT_FLOAT_WITHIN(1e-6f, cases[i].exp_h,
                                 fuzzy_trapmf(cases[i].x, &p.mf_high));
    }

    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, fuzzy_trapmf((float)NAN, &p.mf_low));
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, fuzzy_trapmf(0.5f, NULL));
    return 0;
}

static int test_fuzzify_var_and_partition_of_unity(void)
{
    static const struct {
        float x;
        float l, m, h, nl;
    } points[] = {
        { 0.0f, 1.0f, 0.0f, 0.0f, 0.0f },
        { 0.2f, 1.0f, 0.0f, 0.0f, 0.0f },
        { 0.3f, 0.5f, 0.5f, 0.0f, 0.5f },
        { 0.5f, 0.0f, 1.0f, 0.0f, 1.0f },
        { 0.7f, 0.0f, 0.5f, 0.5f, 0.5f },
        { 0.8f, 0.0f, 0.0f, 1.0f, 1.0f },
        { 1.0f, 0.0f, 0.0f, 1.0f, 1.0f }
    };
    const fusion_params_t p = FUSION_PARAMS_DEFAULT;
    fuzz_mf_t mf;
    size_t i;
    int step;

    for (i = 0; i < sizeof(points) / sizeof(points[0]); i++) {
        fuzzy_fuzzify_var(points[i].x, &p, &mf);
        TEST_ASSERT_FLOAT_WITHIN(1e-6f, points[i].l, mf.l);
        TEST_ASSERT_FLOAT_WITHIN(1e-6f, points[i].m, mf.m);
        TEST_ASSERT_FLOAT_WITHIN(1e-6f, points[i].h, mf.h);
        TEST_ASSERT_FLOAT_WITHIN(1e-6f, points[i].nl, mf.nl);
    }

    for (step = 0; step <= 100; step++) {
        float x = (float)step * 0.01f;
        float expected_nl;
        fuzzy_fuzzify_var(x, &p, &mf);
        TEST_ASSERT_FLOAT_WITHIN(1e-5f, 1.0f, mf.l + mf.m + mf.h);
        expected_nl = (mf.m > mf.h) ? mf.m : mf.h;
        TEST_ASSERT_FLOAT_WITHIN(1e-6f, expected_nl, mf.nl);
    }

    mf.l = 0.5f;
    mf.m = 0.5f;
    mf.h = 0.5f;
    mf.nl = 0.5f;
    fuzzy_fuzzify_var(0.5f, NULL, &mf);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, mf.l);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, mf.m);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, mf.h);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, mf.nl);
    return 0;
}

static int test_build_inputs_gas_max_and_valid(void)
{
    feat_t f;
    float val[FUZZ_COUNT];
    uint8_t valid = 0u;

    memset(&f, 0, sizeof(f));
    f.valid = (uint8_t)((1u << F_ECO2_D) | (1u << F_TVOC_D));

    /* Both valid, eCO2 > TVOC. */
    f.n[F_ECO2_D] = 0.72f;
    f.n[F_TVOC_D] = 0.35f;
    fuzzy_build_inputs(&f, val, &valid);
    TEST_ASSERT_EQUAL_INT(1u << FUZZ_G, valid);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.72f, val[FUZZ_G]);

    /* Both valid, TVOC > eCO2. */
    f.n[F_ECO2_D] = 0.25f;
    f.n[F_TVOC_D] = 0.84f;
    fuzzy_build_inputs(&f, val, &valid);
    TEST_ASSERT_EQUAL_INT(1u << FUZZ_G, valid);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.84f, val[FUZZ_G]);

    /* Only eCO2 valid (invalid TVOC holds 0.99f). */
    f.valid = (uint8_t)(1u << F_ECO2_D);
    f.n[F_ECO2_D] = 0.41f;
    f.n[F_TVOC_D] = 0.99f;
    fuzzy_build_inputs(&f, val, &valid);
    TEST_ASSERT_EQUAL_INT(1u << FUZZ_G, valid);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.41f, val[FUZZ_G]);

    /* Only TVOC valid (invalid eCO2 holds 0.99f). */
    f.valid = (uint8_t)(1u << F_TVOC_D);
    f.n[F_ECO2_D] = 0.99f;
    f.n[F_TVOC_D] = 0.63f;
    fuzzy_build_inputs(&f, val, &valid);
    TEST_ASSERT_EQUAL_INT(1u << FUZZ_G, valid);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.63f, val[FUZZ_G]);

    /* Neither valid -> G = 0 and bit cleared. */
    f.valid = 0u;
    fuzzy_build_inputs(&f, val, &valid);
    TEST_ASSERT_EQUAL_INT(0, valid);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, val[FUZZ_G]);
    return 0;
}

static int test_build_inputs_partial_channels(void)
{
    feat_t f;
    float val[FUZZ_COUNT];
    uint8_t valid = 0u;
    uint8_t expected_mask;

    memset(&f, 0, sizeof(f));
    f.n[F_T_D] = 0.45f;
    f.n[F_T_RATE] = 0.80f; /* invalid bit */
    f.n[F_HUM_D] = 0.90f;  /* invalid bit */
    f.n[F_SMOKE] = 0.70f;
    f.n[F_ECO2_D] = 0.55f;
    f.n[F_TVOC_D] = 0.30f;
    f.n[F_FLAME] = (float)NAN; /* valid bit set, but NAN */
    f.valid = (uint8_t)((1u << F_T_D) | (1u << F_SMOKE) |
                        (1u << F_ECO2_D) | (1u << F_TVOC_D) |
                        (1u << F_FLAME));

    fuzzy_build_inputs(&f, val, &valid);
    expected_mask = (uint8_t)((1u << FUZZ_T) | (1u << FUZZ_S) | (1u << FUZZ_G));
    TEST_ASSERT_EQUAL_INT(expected_mask, valid);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.45f, val[FUZZ_T]);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, val[FUZZ_R]);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.70f, val[FUZZ_S]);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.55f, val[FUZZ_G]);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, val[FUZZ_F]);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, val[FUZZ_H]);

    /* NULL feat_t zeroes outputs cleanly. */
    fuzzy_build_inputs(NULL, val, &valid);
    TEST_ASSERT_EQUAL_INT(0, valid);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, val[FUZZ_T]);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, val[FUZZ_S]);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, val[FUZZ_G]);
    return 0;
}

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

static int test_sugeno_mandatory_vectors(void)
{
    const fusion_params_t p = FUSION_PARAMS_DEFAULT;
    infer_out_t out;
    feat_t f;
    float risk;

    /* VD A (Smoldering): R3(0.5->90), R4(0.5->90), R5(0.5->60) => 80.0 */
    f = make_feat_6(0.3f, 0.0f, 0.7f, 0.7f, 0.0f, 0.0f);
    risk = fuzzy_infer(&p, &f, &out);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 80.0f, risk);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 80.0f, out.risk);
    TEST_ASSERT_EQUAL_INT((int)((1u << 5) | (1u << 6) | (1u << 7)),
                          (int)out.fired);

    /* VD B (Steam): R11(1.0->0) only => 0.0 */
    f = make_feat_6(0.5f, 0.9f, 0.0f, 0.0f, 0.0f, 0.9f);
    risk = fuzzy_infer(&p, &f, &out);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 0.0f, risk);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, out.risk);
    TEST_ASSERT_EQUAL_INT((int)(1u << 13), (int)out.fired);

    /* VD C (Hairdryer): R2b(1.0->30), R7(1.0->30) => 30.0 */
    f = make_feat_6(0.8f, 0.9f, 0.0f, 0.0f, 0.0f, 0.0f);
    risk = fuzzy_infer(&p, &f, &out);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 30.0f, risk);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 30.0f, out.risk);
    TEST_ASSERT_EQUAL_INT((int)((1u << 4) | (1u << 9)), (int)out.fired);

    /* Calibrated M7b rules: R5 (S=M & G=H -> 60) and R6 (T=M & R=M & S=NL -> 60). */
    f = make_feat_6(0.0f, 0.0f, 0.5f, 0.9f, 0.0f, 0.0f);
    risk = fuzzy_infer(&p, &f, &out);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 60.0f, risk);
    TEST_ASSERT_EQUAL_INT((int)(1u << 7), (int)out.fired);

    f = make_feat_6(0.5f, 0.5f, 0.0f, 0.0f, 0.0f, 0.0f);
    risk = fuzzy_infer(&p, &f, &out);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, risk);
    TEST_ASSERT_EQUAL_INT(0, (int)out.fired);

    f = make_feat_6(0.5f, 0.5f, 0.5f, 0.0f, 0.0f, 0.0f);
    risk = fuzzy_infer(&p, &f, &out);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 60.0f, risk);
    TEST_ASSERT_EQUAL_INT((int)(1u << 8), (int)out.fired);
    return 0;
}

static int test_sugeno_csv_replay_samples(void)
{
    static const struct {
        float    t, r, s, g, fl, h;
        float    expected_risk;
        float    tol;
        uint32_t expected_fired;
    } samples[] = {
        /* RUN05_FLAME_PAPER sample 2: R1b(1.0);R8(0.425) -> 72.1053 */
        { 0.025f, 1.0f, 1.0f, 0.315f, 1.0f, 0.0f,
          72.1053f, 0.1f, (1u << 1) | (1u << 10) },
        /* RUN05_FLAME_PAPER sample 4: R1a;R1b;R1c;R2;R3;R4 -> 90.0 */
        { 0.719f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f,
          90.0f, 0.1f,
          (1u << 0) | (1u << 1) | (1u << 2) | (1u << 3) | (1u << 5) | (1u << 6) },
        /* RUN01_SMOLDER_PAPER sample 8: R3;R4 -> 90.0 */
        { 0.261f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f,
          90.0f, 0.1f, (1u << 5) | (1u << 6) },
        /* RUN06_NUISANCE_STEAM sample 4: R11;R12 -> 0.0 */
        { 0.389f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f,
          0.0f, 0.1f, (1u << 13) | (1u << 14) },
        /* RUN09_NUISANCE_AEROSOL sample 4: R9 -> 30.0 */
        { 0.0f, 0.222f, 0.0f, 1.0f, 0.0f, 0.0f,
          30.0f, 0.1f, (1u << 11) },
        /* RUN10_NUISANCE_SUNLIGHT sample 3: R10 -> 30.0 */
        { 0.0f, 0.889f, 0.0f, 0.0f, 1.0f, 0.0f,
          30.0f, 0.1f, (1u << 12) },
        /* RUN01_SMOLDER_PAPER sample 4: S2-2 dead-zone -> sum_w == 0 => 0.0 */
        { 0.0f, 1.0f, 1.0f, 0.420f, 0.0f, 0.0f,
          0.0f, 1e-5f, 0u }
    };
    const fusion_params_t p = FUSION_PARAMS_DEFAULT;
    size_t i;

    for (i = 0; i < sizeof(samples) / sizeof(samples[0]); i++) {
        feat_t f = make_feat_6(samples[i].t, samples[i].r, samples[i].s,
                               samples[i].g, samples[i].fl, samples[i].h);
        infer_out_t out;
        float risk = fuzzy_infer(&p, &f, &out);
        TEST_ASSERT_FLOAT_WITHIN(samples[i].tol, samples[i].expected_risk, risk);
        TEST_ASSERT(out.fired == samples[i].expected_fired,
                    "CSV sample fired bitmask mismatch");
    }
    return 0;
}

static int test_sugeno_invalid_channels_and_min_weight(void)
{
    const fusion_params_t p = FUSION_PARAMS_DEFAULT;
    infer_out_t out;
    feat_t f;
    float risk;

    /* Invalid G (both eCO2 and TVOC invalid) blocks R3 & R5; R4 (G=ANY) fires. */
    f = make_feat_6(0.3f, 0.0f, 0.7f, 0.7f, 0.0f, 0.0f);
    f.valid &= (uint8_t)(~((1u << F_ECO2_D) | (1u << F_TVOC_D)));
    risk = fuzzy_infer(&p, &f, &out);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 90.0f, risk);
    TEST_ASSERT_EQUAL_INT((int)(1u << 6), (int)out.fired);

    /* Only TVOC valid keeps G valid (= 0.7) => matches VD A. */
    f = make_feat_6(0.3f, 0.0f, 0.7f, 0.7f, 0.0f, 0.0f);
    f.valid &= (uint8_t)(~(1u << F_ECO2_D));
    risk = fuzzy_infer(&p, &f, &out);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 80.0f, risk);
    TEST_ASSERT_EQUAL_INT((int)((1u << 5) | (1u << 6) | (1u << 7)),
                          (int)out.fired);

    /* Sub-threshold firing sum (R4 T=M & S=H w=0.0005 < fuzzy_min_weight=1e-3) -> 0.0. */
    f = make_feat_6(0.5f, 0.0f, 0.6001f, 0.0f, 0.0f, 0.0f);
    risk = fuzzy_infer(&p, &f, &out);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, risk);
    TEST_ASSERT_EQUAL_INT((int)(1u << 6), (int)out.fired);
    return 0;
}

static int test_infer_fuzzy_engine_vtable(void)
{
    fusion_params_t custom_p = FUSION_PARAMS_DEFAULT;
    infer_out_t out;
    feat_t vd_a = make_feat_6(0.3f, 0.0f, 0.7f, 0.7f, 0.0f, 0.0f);
    feat_t vd_b = make_feat_6(0.5f, 0.9f, 0.0f, 0.0f, 0.0f, 0.9f);
    float risk;

    TEST_ASSERT_STR_EQUAL("fuzzy", INFER_FUZZY.name);
    TEST_ASSERT(INFER_FUZZY.reset != NULL, "INFER_FUZZY.reset must be non-NULL");
    TEST_ASSERT(INFER_FUZZY.infer != NULL, "INFER_FUZZY.infer must be non-NULL");

    INFER_FUZZY.reset(INFER_FUZZY.ctx);
    risk = INFER_FUZZY.infer(INFER_FUZZY.ctx, &vd_a, &out);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 80.0f, risk);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 80.0f, out.risk);
    TEST_ASSERT_EQUAL_INT((int)((1u << 5) | (1u << 6) | (1u << 7)),
                          (int)out.fired);

    /* out == NULL safely returns risk without crashing. */
    risk = INFER_FUZZY.infer(INFER_FUZZY.ctx, &vd_a, NULL);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 80.0f, risk);

    /* f == NULL safely returns 0.0 and zeroes out. */
    out.risk = 99.0f;
    out.fired = 0xFFu;
    risk = INFER_FUZZY.infer(INFER_FUZZY.ctx, NULL, &out);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, risk);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, out.risk);
    TEST_ASSERT_EQUAL_INT(0, (int)out.fired);

    /* Passing custom fusion_params_t via ctx overrides defaults. */
    custom_p.rules[13].consequent = 25.0f;
    risk = INFER_FUZZY.infer(&custom_p, &vd_b, &out);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 25.0f, risk);
    TEST_ASSERT_EQUAL_INT((int)(1u << 13), (int)out.fired);
    return 0;
}

int main(void)
{
    test_run("trapmf_shoulders_and_edges", test_trapmf_shoulders_and_edges);
    test_run("fuzzify_var_and_partition_of_unity",
             test_fuzzify_var_and_partition_of_unity);
    test_run("build_inputs_gas_max_and_valid",
             test_build_inputs_gas_max_and_valid);
    test_run("build_inputs_partial_channels",
             test_build_inputs_partial_channels);
    test_run("sugeno_mandatory_vectors", test_sugeno_mandatory_vectors);
    test_run("sugeno_csv_replay_samples", test_sugeno_csv_replay_samples);
    test_run("sugeno_invalid_channels_and_min_weight",
             test_sugeno_invalid_channels_and_min_weight);
    test_run("infer_fuzzy_engine_vtable", test_infer_fuzzy_engine_vtable);
    return test_summary();
}
