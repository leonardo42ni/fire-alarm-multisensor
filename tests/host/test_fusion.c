#include "fusion.h"
#include "shared_config.h"
#include "test_util.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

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

static void run_ambient_warmup(fusion_t *f, uint32_t end_ms)
{
    uint32_t t_ms;
    fusion_out_t out;

    for (t_ms = 0u; t_ms <= end_ms; t_ms += 2000u) {
        fusion_in_t in = make_ambient_in(t_ms);
        fusion_update(f, &in, &out);
    }
}

static int test_e2e_warmup_smoldering_freeze_and_latch(void)
{
    fusion_t f;
    fusion_out_t out;
    float b_mq2_before;
    uint32_t t_ms;
    uint32_t latch_t = 0u;
    bool latch_recorded = false;

    fusion_init(&f, NULL, NULL);
    run_ambient_warmup(&f, 120000u);
    TEST_ASSERT_EQUAL_INT(ST_NORMAL, fusion_state(&f));
    TEST_ASSERT(f.feat_st.b_mq2.ready, "MQ2 baseline ready after 120 s");
    b_mq2_before = f.feat_st.b_mq2.val;

    /* Smoldering fire for 20 s (10 reports). */
    for (t_ms = 122000u; t_ms <= 140000u; t_ms += 2000u) {
        fusion_in_t in = {
            .t_ms = t_ms,
            .temp = 33.0f,
            .hum = 55.0f,
            .eco2 = 9000.0f,
            .tvoc = 15000.0f,
            .mq2_mv = 850.0f,
            .flame_mv = 3100.0f,
            .flags = 0u
        };
        fusion_update(&f, &in, &out);
    }
    TEST_ASSERT(!out.warmup, "warmup cleared");
    TEST_ASSERT(!out.insufficient, "channels sufficient");
    TEST_ASSERT_EQUAL_INT(ST_FIRE, out.state);
    TEST_ASSERT(out.risk >= 75.0f, "smoldering reaches high risk");
    TEST_ASSERT_FLOAT_WITHIN(2.0f, b_mq2_before, f.feat_st.b_mq2.val);

    /* Return to ambient so MA filters flush and risk drops < 25.0. */
    for (t_ms = 142000u; t_ms <= 156000u; t_ms += 2000u) {
        fusion_in_t in = make_ambient_in(t_ms);
        fusion_update(&f, &in, &out);
        if (!latch_recorded && out.risk < 25.0f && f.decide.latch_active) {
            latch_t = t_ms;
            latch_recorded = true;
        }
    }
    TEST_ASSERT(latch_recorded, "FIRE latch started after risk dropped < 25");
    TEST_ASSERT_EQUAL_INT(ST_FIRE, fusion_state(&f));

    /* 59 s stays ST_FIRE; 60 s steps down gradually to ST_WARNING. */
    fusion_tick(&f, latch_t + 59000u);
    TEST_ASSERT_EQUAL_INT(ST_FIRE, fusion_state(&f));
    fusion_tick(&f, latch_t + 60000u);
    TEST_ASSERT_EQUAL_INT(ST_WARNING, fusion_state(&f));

    /* 10 more ambient reports step down WARNING -> CAUTION -> NORMAL. */
    t_ms = latch_t + 62000u;
    for (int i = 0; i < 10; i++) {
        fusion_in_t in = make_ambient_in(t_ms + (uint32_t)(i * 2000u));
        fusion_update(&f, &in, &out);
    }
    TEST_ASSERT_EQUAL_INT(ST_NORMAL, out.state);
    return 0;
}

static int test_e2e_steam_nuisance_rejected(void)
{
    fusion_t f;
    fusion_out_t out;
    uint32_t t_ms;
    float temp = 26.0f;

    fusion_init(&f, NULL, NULL);
    run_ambient_warmup(&f, 120000u);

    /* Steam: +12 C/min (+0.4 C per 2 s) for 30 s, hum jumps to 85%, clean air. */
    for (t_ms = 122000u; t_ms <= 150000u; t_ms += 2000u) {
        fusion_in_t in = make_ambient_in(t_ms);
        temp += 0.4f;
        in.temp = temp;
        in.hum = 85.0f;
        fusion_update(&f, &in, &out);
        TEST_ASSERT_EQUAL_INT(ST_NORMAL, out.state);
    }
    return 0;
}

static int test_e2e_hairdryer_nuisance_capped_caution(void)
{
    fusion_t f;
    fusion_out_t out;
    fstate_t peak = ST_NORMAL;
    uint32_t t_ms;
    float temp = 26.0f;

    fusion_init(&f, NULL, NULL);
    run_ambient_warmup(&f, 120000u);

    /* Hairdryer: hot dry air up to 50 C at +15 C/min (+0.5 C per 2 s), no smoke/gas. */
    for (t_ms = 122000u; t_ms <= 180000u; t_ms += 2000u) {
        fusion_in_t in = make_ambient_in(t_ms);
        if (temp < 50.0f) {
            temp += 0.5f;
        }
        in.temp = temp;
        in.hum = 40.0f;
        fusion_update(&f, &in, &out);
        if (out.state > peak) {
            peak = out.state;
        }
        TEST_ASSERT(out.state <= ST_CAUTION, "hairdryer must not reach WARNING/FIRE");
    }
    TEST_ASSERT(peak <= ST_CAUTION, "hairdryer peak state <= ST_CAUTION");
    TEST_ASSERT(out.risk <= 30.5f, "hairdryer steady risk <= 30.5");
    return 0;
}

static int test_e2e_hard_temp_override_during_warmup(void)
{
    fusion_t f;
    fusion_out_t out;
    fusion_in_t in;

    fusion_init(&f, NULL, NULL);

    in = make_ambient_in(0u);
    in.temp = 66.0f;
    in.flags = NODE_FLAG_MQ2_WARM;
    fusion_update(&f, &in, &out);
    TEST_ASSERT(out.warmup, "warmup flag active");
    TEST_ASSERT_EQUAL_INT(ST_NORMAL, out.state);

    in.t_ms = 2000u;
    fusion_update(&f, &in, &out);
    TEST_ASSERT(out.warmup, "warmup flag still active");
    TEST_ASSERT_EQUAL_INT(ST_FIRE, out.state);
    TEST_ASSERT((out.fired & FUSION_FIRED_HARD_TEMP) != 0u,
                "EN 54 hard temp flag must be set");
    return 0;
}

static int test_e2e_custom_params_forwarded_to_fuzzy(void)
{
    fusion_params_t p = FUSION_PARAMS_DEFAULT;
    fusion_t f;
    fusion_out_t out;

    p.base_init_ms = 10000u;
    p.rules[14].consequent = 20.0f; /* Modify Rule 12 (Ambient) consequent. */

    fusion_init(&f, &p, NULL);
    run_ambient_warmup(&f, 8000u);
    {
        fusion_in_t in = make_ambient_in(10000u);
        fusion_update(&f, &in, &out);
    }
    TEST_ASSERT(!out.warmup, "custom 10 s base_init_ms clears warmup");
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 20.0f, out.risk);
    TEST_ASSERT_EQUAL_INT(ST_NORMAL, out.state);
    return 0;
}

typedef struct {
    int      reset_calls;
    int      infer_calls;
    float    fixed_risk;
    uint32_t fixed_fired;
} mock_ctx_t;

static void mock_reset(void *ctx)
{
    mock_ctx_t *m = (mock_ctx_t *)ctx;
    if (m != NULL) {
        m->reset_calls++;
    }
}

static float mock_infer(void *ctx, const feat_t *f, infer_out_t *out)
{
    mock_ctx_t *m = (mock_ctx_t *)ctx;
    (void)f;
    if (m == NULL) {
        return 0.0f;
    }
    m->infer_calls++;
    if (out != NULL) {
        out->risk = m->fixed_risk;
        out->fired = m->fixed_fired;
    }
    return m->fixed_risk;
}

static int test_e2e_mock_engine_swap(void)
{
    mock_ctx_t mock_ctx = { 0, 0, 60.0f, 0x5Au };
    infer_engine_t mock_eng = { "mock", mock_reset, mock_infer, &mock_ctx };
    fusion_t f;
    fusion_out_t out;
    fusion_in_t in;

    fusion_init(&f, NULL, &mock_eng);
    TEST_ASSERT_EQUAL_INT(1, mock_ctx.reset_calls);

    /* During warmup (< 120 s), mock_infer must not be invoked. */
    run_ambient_warmup(&f, 118000u);
    TEST_ASSERT_EQUAL_INT(0, mock_ctx.infer_calls);
    TEST_ASSERT_EQUAL_INT(ST_NORMAL, fusion_state(&f));

    /* Report at 120000 ms completes warmup -> 1st infer call -> ST_NORMAL (N_UP=1/2). */
    in = make_ambient_in(120000u);
    fusion_update(&f, &in, &out);
    TEST_ASSERT(!out.warmup, "warmup cleared at 120 s");
    TEST_ASSERT_EQUAL_INT(1, mock_ctx.infer_calls);
    TEST_ASSERT_FLOAT_WITHIN(1e-4f, 60.0f, out.risk);
    TEST_ASSERT_EQUAL_INT(0x5Au, (int)out.fired);
    TEST_ASSERT_EQUAL_INT(ST_NORMAL, out.state);

    /* Report at 122000 ms -> 2nd consecutive 60.0 -> ST_WARNING (N_UP=2/2). */
    in = make_ambient_in(122000u);
    fusion_update(&f, &in, &out);
    TEST_ASSERT_EQUAL_INT(2, mock_ctx.infer_calls);
    TEST_ASSERT_EQUAL_INT(ST_WARNING, out.state);
    return 0;
}

int main(void)
{
    test_run("e2e_warmup_smoldering_freeze_and_latch",
             test_e2e_warmup_smoldering_freeze_and_latch);
    test_run("e2e_steam_nuisance_rejected", test_e2e_steam_nuisance_rejected);
    test_run("e2e_hairdryer_nuisance_capped_caution",
             test_e2e_hairdryer_nuisance_capped_caution);
    test_run("e2e_hard_temp_override_during_warmup",
             test_e2e_hard_temp_override_during_warmup);
    test_run("e2e_custom_params_forwarded_to_fuzzy",
             test_e2e_custom_params_forwarded_to_fuzzy);
    test_run("e2e_mock_engine_swap", test_e2e_mock_engine_swap);
    return test_summary();
}
