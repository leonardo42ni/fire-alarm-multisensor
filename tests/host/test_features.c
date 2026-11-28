#include "test_util.h"

#include <math.h>
#include "fusion_features.h"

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

int main(void)
{
    test_run("med3_spike_and_permutations", test_med3_spike_and_permutations);
    test_run("ma_ma3_and_ma5", test_ma_ma3_and_ma5);
    test_run("ols_ramp_10c_per_min", test_ols_ramp_10c_per_min);
    test_run("ols_min_samples_and_span", test_ols_min_samples_and_span);
    test_run("ols_uint32_wraparound", test_ols_uint32_wraparound);
    test_run("ols_window_eviction_and_cooling", test_ols_window_eviction_and_cooling);
    test_run("med3_into_ols_spike_immunity", test_med3_into_ols_spike_immunity);
    return test_summary();
}
