#include "test_util.h"

#include <math.h>
#include <string.h>
#include "fusion_features.h"
#include "shared_config.h"

static int test_med3_spike_and_permutations(void)
{
    med3_t m;

    med3_reset(&m);
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 25.0, med3_push(&m, 25.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 25.5, med3_push(&m, 26.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 26.0, med3_push(&m, 99.0f));

    /* Reset and verify single-sample spike suppression (25.0, 99.0, 25.2 -> 25.2). */
    med3_reset(&m);
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 25.0, med3_push(&m, 25.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 62.0, med3_push(&m, 99.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 25.2, med3_push(&m, 25.2f));
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 25.4, med3_push(&m, 25.4f));

    /* Descending and tied inputs. */
    med3_reset(&m);
    med3_push(&m, 30.0f);
    med3_push(&m, 20.0f);
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 20.0, med3_push(&m, 10.0f));

    med3_reset(&m);
    med3_push(&m, 10.0f);
    med3_push(&m, 20.0f);
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 10.0, med3_push(&m, 10.0f));
    return 0;
}

static int test_ma_ma3_and_ma5(void)
{
    ma_t ma;

    ma_reset(&ma, FUSION_MA3_LEN);
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 10.0, ma_push(&ma, 10.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 15.0, ma_push(&ma, 20.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 20.0, ma_push(&ma, 30.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 30.0, ma_push(&ma, 40.0f));

    ma_reset(&ma, FUSION_MA5_LEN);
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 100.0, ma_push(&ma, 100.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 105.0, ma_push(&ma, 110.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 100.0, ma_push(&ma, 90.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 101.25, ma_push(&ma, 105.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 100.0, ma_push(&ma, 95.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 110.0, ma_push(&ma, 150.0f));

    /* Window clamping: 0 -> 1, 99 -> FUSION_MA5_LEN (5). */
    ma_reset(&ma, 0u);
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 10.0, ma_push(&ma, 10.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 20.0, ma_push(&ma, 20.0f));

    ma_reset(&ma, 99u);
    ma_push(&ma, 1.0f);
    ma_push(&ma, 2.0f);
    ma_push(&ma, 3.0f);
    ma_push(&ma, 4.0f);
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 3.0, ma_push(&ma, 5.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 4.0, ma_push(&ma, 6.0f));
    return 0;
}

static int test_ols_ramp_10c_per_min(void)
{
    const fusion_params_t p = FUSION_PARAMS_DEFAULT;
    ols_t                 ols;
    float                 slope = -1.0f;
    uint32_t              t_ms;

    ols_reset(&ols);
    for (t_ms = 0u; t_ms <= 60000u; t_ms += 2000u) {
        float temp = 25.0f + 10.0f * ((float)t_ms / 60000.0f);
        ols_push(&ols, t_ms, temp, p.ols_window_ms);
    }

    TEST_ASSERT(ols_slope_c_per_min(&ols, p.ols_min_samples, p.ols_min_span_ms, &slope),
                "expected valid OLS slope for 60 s ramp");
    TEST_ASSERT_FLOAT_WITHIN(0.5, 10.0, slope);
    return 0;
}

static int test_ols_min_samples_and_span(void)
{
    const fusion_params_t p = FUSION_PARAMS_DEFAULT;
    ols_t                 ols;
    float                 slope = 99.0f;
    uint32_t              t_ms;

    /* 2 samples spanning 30 s -> invalid. */
    ols_reset(&ols);
    ols_push(&ols, 0u, 25.0f, p.ols_window_ms);
    ols_push(&ols, 30000u, 30.0f, p.ols_window_ms);
    TEST_ASSERT(!ols_slope_c_per_min(&ols, p.ols_min_samples, p.ols_min_span_ms, &slope),
                "2 samples must be invalid");
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 0.0, slope);

    /* 10 samples spanning 18 s -> invalid (< 20 s). */
    ols_reset(&ols);
    for (t_ms = 0u; t_ms <= 18000u; t_ms += 2000u) {
        ols_push(&ols, t_ms, 25.0f + 0.1f * (float)(t_ms / 2000u), p.ols_window_ms);
    }
    TEST_ASSERT(!ols_slope_c_per_min(&ols, p.ols_min_samples, p.ols_min_span_ms, &slope),
                "< 20 s span must be invalid");
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 0.0, slope);

    /* Exact boundary: 3 samples spanning 20 s (1 C / 10 s = 6 C / min). */
    ols_reset(&ols);
    ols_push(&ols, 0u, 25.0f, p.ols_window_ms);
    ols_push(&ols, 10000u, 26.0f, p.ols_window_ms);
    ols_push(&ols, 20000u, 27.0f, p.ols_window_ms);
    TEST_ASSERT(ols_slope_c_per_min(&ols, p.ols_min_samples, p.ols_min_span_ms, &slope),
                "boundary 3 samples / 20 s must be valid");
    TEST_ASSERT_FLOAT_WITHIN(0.01, 6.0, slope);
    return 0;
}

static int test_ols_uint32_wraparound(void)
{
    const fusion_params_t p = FUSION_PARAMS_DEFAULT;
    const uint32_t        t0 = 0xFFFFB1E0u; /* UINT32_MAX + 1 - 20000 */
    ols_t                 ols;
    float                 slope = 0.0f;
    uint32_t              i;

    ols_reset(&ols);
    for (i = 0u; i <= 20u; i++) {
        uint32_t dt_ms = i * 2000u;
        uint32_t t_ms = t0 + dt_ms;
        float    temp = 24.0f + 10.0f * ((float)dt_ms / 60000.0f);
        ols_push(&ols, t_ms, temp, p.ols_window_ms);
    }

    TEST_ASSERT(ols_slope_c_per_min(&ols, p.ols_min_samples, p.ols_min_span_ms, &slope),
                "wraparound OLS slope must be valid");
    TEST_ASSERT_FLOAT_WITHIN(0.5, 10.0, slope);
    return 0;
}

static int test_ols_window_eviction_and_cooling(void)
{
    const fusion_params_t p = FUSION_PARAMS_DEFAULT;
    ols_t                 ols;
    float                 slope = 0.0f;
    uint32_t              t_ms;

    /* Flat 25 C for first 60 s, then +10 C/min ramp from 62 s .. 122 s. */
    ols_reset(&ols);
    for (t_ms = 0u; t_ms <= 60000u; t_ms += 2000u) {
        ols_push(&ols, t_ms, 25.0f, p.ols_window_ms);
    }
    for (t_ms = 62000u; t_ms <= 122000u; t_ms += 2000u) {
        float temp = 25.0f + 10.0f * ((float)(t_ms - 60000u) / 60000.0f);
        ols_push(&ols, t_ms, temp, p.ols_window_ms);
    }
    TEST_ASSERT(ols_slope_c_per_min(&ols, p.ols_min_samples, p.ols_min_span_ms, &slope),
                "expected valid slope after stale window eviction");
    TEST_ASSERT_FLOAT_WITHIN(0.5, 10.0, slope);

    /* Cooling ramp (-6 C/min) + NaN rejection. */
    ols_reset(&ols);
    for (t_ms = 0u; t_ms <= 40000u; t_ms += 2000u) {
        float temp = 40.0f - 6.0f * ((float)t_ms / 60000.0f);
        ols_push(&ols, t_ms, temp, p.ols_window_ms);
    }
    ols_push(&ols, 42000u, (float)NAN, p.ols_window_ms);
    TEST_ASSERT(ols_slope_c_per_min(&ols, p.ols_min_samples, p.ols_min_span_ms, &slope),
                "expected valid cooling slope ignoring NaN");
    TEST_ASSERT_FLOAT_WITHIN(0.1, -6.0, slope);
    return 0;
}

static int test_med3_into_ols_spike_immunity(void)
{
    const fusion_params_t p = FUSION_PARAMS_DEFAULT;
    med3_t                m;
    ols_t                 ols;
    float                 slope = 0.0f;
    uint32_t              t_ms;

    med3_reset(&m);
    ols_reset(&ols);
    for (t_ms = 0u; t_ms <= 60000u; t_ms += 2000u) {
        float raw = 25.0f + 10.0f * ((float)t_ms / 60000.0f);
        if (t_ms == 30000u) {
            raw = 90.0f;
        }
        ols_push(&ols, t_ms, med3_push(&m, raw), p.ols_window_ms);
    }

    TEST_ASSERT(ols_slope_c_per_min(&ols, p.ols_min_samples, p.ols_min_span_ms, &slope),
                "expected valid OLS slope with single-sample spike filtered");
    TEST_ASSERT_FLOAT_WITHIN(0.5, 10.0, slope);
    return 0;
}

static fusion_in_t make_ambient(uint32_t t_ms)
{
    fusion_in_t in = {
        .t_ms = t_ms,
        .temp = 25.0f,
        .hum = 50.0f,
        .eco2 = 400.0f,
        .tvoc = 10.0f,
        .mq2_mv = 1000.0f,
        .flame_mv = 3000.0f,
        .flags = 0u
    };
    return in;
}

static int test_norm_clamp_bounds(void)
{
    TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.0, norm_clamp(1.0f, 2.0f, 20.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.0, norm_clamp(2.0f, 2.0f, 20.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.5, norm_clamp(11.0f, 2.0f, 20.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-6, 1.0, norm_clamp(20.0f, 2.0f, 20.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-6, 1.0, norm_clamp(30.0f, 2.0f, 20.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.0, norm_clamp(5.0f, 10.0f, 10.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.0, norm_clamp(5.0f, 10.0f, 5.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.0, norm_clamp((float)NAN, 2.0f, 20.0f));
    return 0;
}

static int test_base_init_ema_freeze_and_wrap(void)
{
    const fusion_params_t p = FUSION_PARAMS_DEFAULT;
    base_ch_t             b;
    uint32_t              t_ms;
    float                 expected;
    float                 frozen_val;

    base_reset(&b);
    for (t_ms = 0u; t_ms < 120000u; t_ms += 2000u) {
        TEST_ASSERT(!base_update(&b, 25.0f, t_ms, true, &p),
                    "baseline must not be ready before 120 s");
    }
    TEST_ASSERT(base_update(&b, 25.0f, 120000u, true, &p),
                "baseline must be ready at 120 s");
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 25.0, b.val);

    /* EMA tracking step (dt = 2 s). */
    TEST_ASSERT(base_update(&b, 35.0f, 122000u, true, &p), "EMA ready");
    expected = 25.0f + (1.0f - expf(-2.0f / 600.0f)) * 10.0f;
    TEST_ASSERT_FLOAT_WITHIN(1e-4, expected, b.val);

    /* Freeze for 120 s at 80 C -> bit-for-bit identical, then smooth unfreeze. */
    frozen_val = b.val;
    for (t_ms = 124000u; t_ms <= 242000u; t_ms += 2000u) {
        TEST_ASSERT(base_update(&b, 80.0f, t_ms, false, &p), "frozen stays ready");
        TEST_ASSERT(memcmp(&b.val, &frozen_val, sizeof(float)) == 0,
                    "frozen baseline must stay bit-for-bit unchanged");
    }
    TEST_ASSERT(base_update(&b, 35.0f, 244000u, true, &p), "unfreeze ready");
    expected = frozen_val + (1.0f - expf(-2.0f / 600.0f)) * (35.0f - frozen_val);
    TEST_ASSERT_FLOAT_WITHIN(1e-4, expected, b.val);

    /* uint32_t wraparound across 0xFFFFFFFF during init and EMA. */
    base_reset(&b);
    for (t_ms = 0u; t_ms < 120000u; t_ms += 2000u) {
        TEST_ASSERT(!base_update(&b, 22.0f, 0xFFFF15A0u + t_ms, true, &p),
                    "wrap init not ready before 120 s");
    }
    TEST_ASSERT(base_update(&b, 22.0f, 0xFFFF15A0u + 120000u, true, &p),
                "wrap init ready at 120 s");
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 22.0, b.val);
    TEST_ASSERT(base_update(&b, 32.0f, 0xFFFF15A0u + 122000u, true, &p),
                "wrap EMA step");
    expected = 22.0f + (1.0f - expf(-2.0f / 600.0f)) * 10.0f;
    TEST_ASSERT_FLOAT_WITHIN(1e-4, expected, b.val);
    return 0;
}

static int test_feat_warmup_and_staggered_init(void)
{
    const fusion_params_t p = FUSION_PARAMS_DEFAULT;
    feat_state_t          st;
    feat_t                f;
    bool                  warmup = false;
    bool                  insuff = false;
    uint32_t              t_ms;
    int                   i;

    feat_init(&st);
    for (t_ms = 0u; t_ms < 120000u; t_ms += 2000u) {
        fusion_in_t in = make_ambient(t_ms);
        feat_update(&st, &p, &in, true, &f, &warmup, &insuff);
        TEST_ASSERT(warmup, "must stay in warmup before 120 s");
        TEST_ASSERT(insuff, "must be insufficient before temp baseline ready");
        TEST_ASSERT((f.valid & (uint8_t)~(1u << F_T_RATE)) == 0u,
                    "only F_T_RATE may become valid before baseline init");
        for (i = 0; i < F_COUNT; i++) {
            if (i != F_T_RATE) {
                TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.0, f.x[i]);
                TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.0, f.n[i]);
            }
        }
        if (t_ms == 20000u) {
            TEST_ASSERT((f.valid & (1u << F_T_RATE)) != 0u,
                        "F_T_RATE valid at 20 s span");
        }
    }

    {
        fusion_in_t in = make_ambient(120000u);
        feat_update(&st, &p, &in, true, &f, &warmup, &insuff);
        TEST_ASSERT(!warmup, "warmup completes at 120 s");
        TEST_ASSERT(!insuff, "all channels valid at 120 s");
        TEST_ASSERT_EQUAL_INT(0x7Fu, f.valid);
        for (i = 0; i < F_COUNT; i++) {
            TEST_ASSERT_FLOAT_WITHIN(1e-5, 0.0, f.n[i]);
        }
    }

    /* Staggered warmup: MQ-2 warms up until 180 s while temp/gas finish at 120 s. */
    feat_init(&st);
    for (t_ms = 0u; t_ms <= 180000u; t_ms += 2000u) {
        fusion_in_t in = make_ambient(t_ms);
        in.flags = NODE_FLAG_MQ2_WARM;
        feat_update(&st, &p, &in, true, &f, &warmup, &insuff);
        TEST_ASSERT(warmup, "MQ2_WARM keeps warmup=true");
        TEST_ASSERT((f.valid & (1u << F_SMOKE)) == 0u,
                    "F_SMOKE must stay invalid during MQ2_WARM");
    }
    {
        fusion_in_t in = make_ambient(182000u);
        feat_update(&st, &p, &in, true, &f, &warmup, &insuff);
        TEST_ASSERT(!warmup, "exits warmup using temp+gas once MQ2_WARM clears");
        TEST_ASSERT(!insuff, "sufficient via gas channels");
        TEST_ASSERT((f.valid & (1u << F_SMOKE)) == 0u,
                    "F_SMOKE still initializing its 120 s baseline");
    }
    for (t_ms = 184000u; t_ms <= 300000u; t_ms += 2000u) {
        fusion_in_t in = make_ambient(t_ms);
        feat_update(&st, &p, &in, true, &f, &warmup, &insuff);
        TEST_ASSERT((f.valid & (1u << F_SMOKE)) == 0u,
                    "F_SMOKE not ready before 120 s from first valid sample");
    }
    {
        fusion_in_t in = make_ambient(302000u);
        feat_update(&st, &p, &in, true, &f, &warmup, &insuff);
        TEST_ASSERT((f.valid & (1u << F_SMOKE)) != 0u,
                    "F_SMOKE becomes valid after its own 120 s init");
    }
    return 0;
}

static int test_feat_baseline_freeze_and_full_scaling(void)
{
    fusion_params_t p = FUSION_PARAMS_DEFAULT;
    feat_state_t    st;
    feat_t          f;
    bool            warmup = false;
    bool            insuff = false;
    uint32_t        t_ms;
    int             i;

    feat_init(&st);
    for (t_ms = 0u; t_ms <= 120000u; t_ms += 2000u) {
        fusion_in_t in = make_ambient(t_ms);
        feat_update(&st, &p, &in, true, &f, &warmup, &insuff);
    }

    /* Freeze baseline and feed +10 C/min ramp + fire gas/smoke/flame + falling RH. */
    for (t_ms = 122000u; t_ms <= 180000u; t_ms += 2000u) {
        fusion_in_t in = {
            .t_ms = t_ms,
            .temp = 25.0f + 10.0f * ((float)(t_ms - 120000u) / 60000.0f),
            .hum = 45.0f,
            .eco2 = 5400.0f,
            .tvoc = 7510.0f,
            .mq2_mv = 1300.0f,
            .flame_mv = 2100.0f,
            .flags = 0u
        };
        feat_update(&st, &p, &in, false, &f, &warmup, &insuff);
    }

    TEST_ASSERT_FLOAT_WITHIN(1e-5, 25.0, st.b_temp.val);
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 1000.0, st.b_mq2.val);
    TEST_ASSERT_FLOAT_WITHIN(0.5, 10.0, f.x[F_T_RATE]);
    TEST_ASSERT(f.x[F_T_D] > 8.0f, "F_T_D reflects frozen 25 C baseline");
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 0.0, f.x[F_HUM_D]);
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 0.0, f.n[F_HUM_D]);
    TEST_ASSERT_FLOAT_WITHIN(1e-4, 0.30, f.x[F_SMOKE]);
    TEST_ASSERT_FLOAT_WITHIN(1e-4, 0.5, f.n[F_SMOKE]);
    TEST_ASSERT_FLOAT_WITHIN(1e-3, 5000.0, f.x[F_ECO2_D]);
    TEST_ASSERT_FLOAT_WITHIN(1e-3, 0.5, f.n[F_ECO2_D]);
    TEST_ASSERT_FLOAT_WITHIN(1e-3, 7500.0, f.x[F_TVOC_D]);
    TEST_ASSERT_FLOAT_WITHIN(1e-3, 0.5, f.n[F_TVOC_D]);
    TEST_ASSERT_FLOAT_WITHIN(1e-4, 0.30, f.x[F_FLAME]);
    TEST_ASSERT_FLOAT_WITHIN(1e-4, 0.5, f.n[F_FLAME]);

    /* Positive humidity delta + inverted flame AO + upper [0,1] clamping. */
    p.flame_ao_inverted = true;
    for (t_ms = 182000u; t_ms <= 190000u; t_ms += 2000u) {
        fusion_in_t in = {
            .t_ms = t_ms,
            .temp = 80.0f,
            .hum = 55.25f,
            .eco2 = 10000.0f,
            .tvoc = 16000.0f,
            .mq2_mv = 3000.0f,
            .flame_mv = 3900.0f,
            .flags = 0u
        };
        feat_update(&st, &p, &in, false, &f, &warmup, &insuff);
    }
    TEST_ASSERT_FLOAT_WITHIN(1e-4, 5.25, f.x[F_HUM_D]);
    TEST_ASSERT_FLOAT_WITHIN(1e-4, 0.5, f.n[F_HUM_D]);
    TEST_ASSERT_FLOAT_WITHIN(1e-4, 0.30, f.x[F_FLAME]);
    TEST_ASSERT_FLOAT_WITHIN(1e-4, 0.5, f.n[F_FLAME]);
    for (i = 0; i < F_COUNT; i++) {
        TEST_ASSERT(f.n[i] >= 0.0f && f.n[i] <= 1.0f, "n[i] clamped in [0, 1]");
    }
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 1.0, f.n[F_SMOKE]);
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 1.0, f.n[F_ECO2_D]);
    TEST_ASSERT_FLOAT_WITHIN(1e-5, 1.0, f.n[F_TVOC_D]);
    return 0;
}

static int test_feat_channel_faults_and_flame_do(void)
{
    const fusion_params_t p = FUSION_PARAMS_DEFAULT;
    feat_state_t          st;
    feat_t                f;
    bool                  warmup = false;
    bool                  insuff = false;
    uint32_t              t_ms;

    feat_init(&st);
    for (t_ms = 0u; t_ms <= 120000u; t_ms += 2000u) {
        fusion_in_t in = make_ambient(t_ms);
        feat_update(&st, &p, &in, true, &f, &warmup, &insuff);
    }

    /* SHT31 fail invalidates F_T_D, F_T_RATE, F_HUM_D and sets insufficient. */
    {
        fusion_in_t in = make_ambient(122000u);
        in.flags = NODE_FLAG_SHT_FAIL;
        feat_update(&st, &p, &in, false, &f, &warmup, &insuff);
        TEST_ASSERT(insuff, "SHT_FAIL causes insufficient");
        TEST_ASSERT((f.valid & ((1u << F_T_D) | (1u << F_T_RATE) | (1u << F_HUM_D))) == 0u,
                    "SHT_FAIL clears thermal/humidity valid bits");
        TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.0, f.x[F_T_D]);
        TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.0, f.n[F_T_D]);
        TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.0, f.x[F_HUM_D]);
    }

    /* GAS_BAD | ADC_FAULT invalidates smoke, gas, analog flame. */
    {
        fusion_in_t in = make_ambient(124000u);
        in.flags = NODE_FLAG_GAS_BAD | NODE_FLAG_ADC_FAULT;
        feat_update(&st, &p, &in, false, &f, &warmup, &insuff);
        TEST_ASSERT(warmup, "GAS_BAD sets warmup");
        TEST_ASSERT(insuff, "loss of all 3 gas/smoke channels sets insufficient");
        TEST_ASSERT((f.valid & ((1u << F_SMOKE) | (1u << F_ECO2_D) |
                                (1u << F_TVOC_D) | (1u << F_FLAME))) == 0u,
                    "GAS_BAD | ADC_FAULT clears gas/smoke/flame bits");
    }

    /* ADC_FAULT | FLAME_DO: smoke invalid, digital flame forces valid & n=1.0. */
    {
        fusion_in_t in = make_ambient(126000u);
        in.flags = NODE_FLAG_ADC_FAULT | NODE_FLAG_FLAME_DO;
        feat_update(&st, &p, &in, false, &f, &warmup, &insuff);
        TEST_ASSERT(!insuff, "gas channels keep system sufficient");
        TEST_ASSERT((f.valid & (1u << F_SMOKE)) == 0u, "ADC_FAULT clears smoke");
        TEST_ASSERT((f.valid & (1u << F_FLAME)) != 0u, "FLAME_DO forces F_FLAME valid");
        TEST_ASSERT_FLOAT_WITHIN(1e-5, 1.0, f.n[F_FLAME]);
        TEST_ASSERT_FLOAT_WITHIN(1e-5, p.norm_hi[F_FLAME], f.x[F_FLAME]);
    }

    /* Zero MQ-2 baseline must not divide by zero / produce NaN. */
    feat_init(&st);
    for (t_ms = 0u; t_ms <= 120000u; t_ms += 2000u) {
        fusion_in_t in = make_ambient(t_ms);
        in.mq2_mv = 0.0f;
        feat_update(&st, &p, &in, true, &f, &warmup, &insuff);
    }
    TEST_ASSERT((f.valid & (1u << F_SMOKE)) == 0u, "zero baseline disables F_SMOKE");
    TEST_ASSERT_FLOAT_WITHIN(1e-6, 0.0, f.x[F_SMOKE]);
    return 0;
}

int main(void)
{
    test_run("med3_spike_and_permutations", test_med3_spike_and_permutations);
    test_run("ma_ma3_and_ma5", test_ma_ma3_and_ma5);
    test_run("ols_ramp_10c_per_min", test_ols_ramp_10c_per_min);
    test_run("ols_min_samples_and_span", test_ols_min_samples_and_span);
    test_run("ols_uint32_wraparound", test_ols_uint32_wraparound);
    test_run("ols_window_eviction_and_cooling", test_ols_window_eviction_and_cooling);
    test_run("med3_into_ols_spike_immunity", test_med3_into_ols_spike_immunity);
    test_run("norm_clamp_bounds", test_norm_clamp_bounds);
    test_run("base_init_ema_freeze_and_wrap", test_base_init_ema_freeze_and_wrap);
    test_run("feat_warmup_and_staggered_init", test_feat_warmup_and_staggered_init);
    test_run("feat_baseline_freeze_and_full_scaling", test_feat_baseline_freeze_and_full_scaling);
    test_run("feat_channel_faults_and_flame_do", test_feat_channel_faults_and_flame_do);
    return test_summary();
}
