#include "fusion_decide.h"
#include "fusion_infer.h"
#include "test_util.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static int test_escalation_n_up_and_min_target(void)
{
    const fusion_params_t p = FUSION_PARAMS_DEFAULT;
    decide_state_t st;
    uint32_t fired = 0u;

    /* 1 sample >= 25 holds ST_NORMAL; 2nd consecutive promotes to ST_CAUTION. */
    decide_init(&st);
    TEST_ASSERT_EQUAL_INT(ST_NORMAL,
                          decide_update(&st, &p, 0u, 30.0f, 26.0f, true,
                                        false, false, &fired));
    TEST_ASSERT_EQUAL_INT(ST_CAUTION,
                          decide_update(&st, &p, 2000u, 30.0f, 26.0f, true,
                                        false, false, &fired));

    /* CAUTION then single FIRE spike (85) escalates ONLY to ST_CAUTION. */
    decide_init(&st);
    TEST_ASSERT_EQUAL_INT(ST_NORMAL,
                          decide_update(&st, &p, 0u, 30.0f, 26.0f, true,
                                        false, false, &fired));
    TEST_ASSERT_EQUAL_INT(ST_CAUTION,
                          decide_update(&st, &p, 2000u, 85.0f, 28.0f, true,
                                        false, false, &fired));
    TEST_ASSERT_EQUAL_INT(ST_CAUTION,
                          decide_update(&st, &p, 4000u, 30.0f, 28.0f, true,
                                        false, false, &fired));

    /* Rapid fire: 30, 85, 85 -> sample 2 ST_CAUTION, sample 3 ST_FIRE. */
    decide_init(&st);
    TEST_ASSERT_EQUAL_INT(ST_NORMAL,
                          decide_update(&st, &p, 0u, 30.0f, 26.0f, true,
                                        false, false, &fired));
    TEST_ASSERT_EQUAL_INT(ST_CAUTION,
                          decide_update(&st, &p, 2000u, 85.0f, 28.0f, true,
                                        false, false, &fired));
    TEST_ASSERT_EQUAL_INT(ST_FIRE,
                          decide_update(&st, &p, 4000u, 85.0f, 29.0f, true,
                                        false, false, &fired));

    /* Direct fire: 80 x 2 promotes ST_NORMAL -> ST_FIRE. */
    decide_init(&st);
    TEST_ASSERT_EQUAL_INT(ST_NORMAL,
                          decide_update(&st, &p, 0u, 80.0f, 28.0f, true,
                                        false, false, &fired));
    TEST_ASSERT_EQUAL_INT(ST_FIRE,
                          decide_update(&st, &p, 2000u, 80.0f, 29.0f, true,
                                        false, false, &fired));
    return 0;
}

static int test_hysteresis_and_oscillation_rejection(void)
{
    static const float osc_caution[] = {
        26.0f, 26.0f, 20.0f, 26.0f, 20.0f, 18.0f, 26.0f, 16.0f, 26.0f, 20.0f,
        26.0f, 17.0f, 26.0f, 22.0f, 26.0f, 16.0f, 26.0f, 19.0f, 26.0f, 20.0f
    };
    static const float osc_warning[] = {
        55.0f, 55.0f, 42.0f, 55.0f, 42.0f, 41.0f, 55.0f, 45.0f, 55.0f, 40.0f
    };
    const fusion_params_t p = FUSION_PARAMS_DEFAULT;
    decide_state_t st;
    fstate_t prev;
    int transitions = 0;
    size_t i;

    decide_init(&st);
    prev = st.state;
    for (i = 0; i < sizeof(osc_caution) / sizeof(osc_caution[0]); i++) {
        fstate_t cur = decide_update(&st, &p, (uint32_t)(i * 2000u),
                                     osc_caution[i], 26.0f, true,
                                     false, false, NULL);
        if (cur != prev) {
            transitions++;
            prev = cur;
        }
    }
    TEST_ASSERT_EQUAL_INT(1, transitions);
    TEST_ASSERT_EQUAL_INT(ST_CAUTION, st.state);

    /* Oscillation around th_warning (50) with hysteresis floor 40 stays ST_WARNING. */
    decide_init(&st);
    for (i = 0; i < sizeof(osc_warning) / sizeof(osc_warning[0]); i++) {
        decide_update(&st, &p, (uint32_t)(i * 2000u),
                      osc_warning[i], 28.0f, true, false, false, NULL);
    }
    TEST_ASSERT_EQUAL_INT(ST_WARNING, st.state);

    /* 4 reports < 15 followed by 1 report in hysteresis band [15, 25) resets down_cnt. */
    decide_init(&st);
    decide_update(&st, &p, 0u, 30.0f, 26.0f, true, false, false, NULL);
    TEST_ASSERT_EQUAL_INT(ST_CAUTION,
                          decide_update(&st, &p, 2000u, 30.0f, 26.0f, true,
                                        false, false, NULL));
    for (i = 0; i < 4u; i++) {
        TEST_ASSERT_EQUAL_INT(ST_CAUTION,
                              decide_update(&st, &p, (uint32_t)(4000u + i * 2000u),
                                            10.0f, 26.0f, true,
                                            false, false, NULL));
    }
    TEST_ASSERT_EQUAL_INT(ST_CAUTION,
                          decide_update(&st, &p, 12000u, 20.0f, 26.0f, true,
                                        false, false, NULL));
    TEST_ASSERT_EQUAL_INT(0, st.down_cnt);
    return 0;
}

static int test_deescalation_n_down_one_level_at_a_time(void)
{
    const fusion_params_t p = FUSION_PARAMS_DEFAULT;
    decide_state_t st;
    int k;

    decide_init(&st);
    decide_update(&st, &p, 0u, 60.0f, 27.0f, true, false, false, NULL);
    TEST_ASSERT_EQUAL_INT(ST_WARNING,
                          decide_update(&st, &p, 2000u, 60.0f, 27.0f, true,
                                        false, false, NULL));

    /* Feed risk = 0.0: reports 1..4 stay WARNING, report 5 -> CAUTION. */
    for (k = 1; k <= 4; k++) {
        TEST_ASSERT_EQUAL_INT(ST_WARNING,
                              decide_update(&st, &p, (uint32_t)(2000u + k * 2000u),
                                            0.0f, 25.0f, true,
                                            false, false, NULL));
    }
    TEST_ASSERT_EQUAL_INT(ST_CAUTION,
                          decide_update(&st, &p, 12000u, 0.0f, 25.0f, true,
                                        false, false, NULL));

    /* Reports 6..9 stay CAUTION, report 10 -> NORMAL. */
    for (k = 6; k <= 9; k++) {
        TEST_ASSERT_EQUAL_INT(ST_CAUTION,
                              decide_update(&st, &p, (uint32_t)(2000u + k * 2000u),
                                            0.0f, 25.0f, true,
                                            false, false, NULL));
    }
    TEST_ASSERT_EQUAL_INT(ST_NORMAL,
                          decide_update(&st, &p, 22000u, 0.0f, 25.0f, true,
                                        false, false, NULL));
    return 0;
}

static int test_fire_latch_60s_and_gradual_stepdown(void)
{
    const fusion_params_t p = FUSION_PARAMS_DEFAULT;
    decide_state_t st;
    uint32_t t;
    int k;

    decide_init(&st);
    decide_update(&st, &p, 0u, 85.0f, 30.0f, true, false, false, NULL);
    TEST_ASSERT_EQUAL_INT(ST_FIRE,
                          decide_update(&st, &p, 2000u, 85.0f, 31.0f, true,
                                        false, false, NULL));

    /* Start latch at t=4000, hold through 34000, then reset at t=40000 (risk=26). */
    TEST_ASSERT_EQUAL_INT(ST_FIRE,
                          decide_update(&st, &p, 4000u, 10.0f, 28.0f, true,
                                        false, false, NULL));
    TEST_ASSERT_EQUAL_INT(ST_FIRE, decide_tick(&st, &p, 34000u));
    TEST_ASSERT_EQUAL_INT(ST_FIRE,
                          decide_update(&st, &p, 40000u, 26.0f, 28.0f, true,
                                        false, false, NULL));
    TEST_ASSERT_EQUAL_INT(ST_FIRE, decide_tick(&st, &p, 65000u));

    /* Restart latch at t=66000; still ST_FIRE at 125000; steps to ST_WARNING at 126000. */
    TEST_ASSERT_EQUAL_INT(ST_FIRE,
                          decide_update(&st, &p, 66000u, 10.0f, 26.0f, true,
                                        false, false, NULL));
    TEST_ASSERT_EQUAL_INT(ST_FIRE, decide_tick(&st, &p, 125000u));
    TEST_ASSERT_EQUAL_INT(ST_WARNING, decide_tick(&st, &p, 126000u));

    /* Gradual step-down after latch clear: 5 x 0 -> CAUTION, 5 more -> NORMAL. */
    for (k = 0; k < 4; k++) {
        TEST_ASSERT_EQUAL_INT(ST_WARNING,
                              decide_update(&st, &p, (uint32_t)(128000u + k * 2000u),
                                            0.0f, 25.0f, true,
                                            false, false, NULL));
    }
    TEST_ASSERT_EQUAL_INT(ST_CAUTION,
                          decide_update(&st, &p, 136000u, 0.0f, 25.0f, true,
                                        false, false, NULL));
    for (k = 0; k < 4; k++) {
        TEST_ASSERT_EQUAL_INT(ST_CAUTION,
                              decide_update(&st, &p, (uint32_t)(138000u + k * 2000u),
                                            0.0f, 25.0f, true,
                                            false, false, NULL));
    }
    TEST_ASSERT_EQUAL_INT(ST_NORMAL,
                          decide_update(&st, &p, 146000u, 0.0f, 25.0f, true,
                                        false, false, NULL));

    /* uint32_t wraparound during 60 s FIRE latch. */
    decide_init(&st);
    t = 0xFFFF8AD0u - 4000u; /* ~34 s before wrap */
    decide_update(&st, &p, t, 85.0f, 30.0f, true, false, false, NULL);
    TEST_ASSERT_EQUAL_INT(ST_FIRE,
                          decide_update(&st, &p, t + 2000u, 85.0f, 31.0f, true,
                                        false, false, NULL));
    TEST_ASSERT_EQUAL_INT(ST_FIRE,
                          decide_update(&st, &p, 0xFFFF8AD0u, 10.0f, 27.0f, true,
                                        false, false, NULL));
    TEST_ASSERT_EQUAL_INT(ST_FIRE, decide_tick(&st, &p, 29000u));
    TEST_ASSERT_EQUAL_INT(ST_WARNING, decide_tick(&st, &p, 30000u));
    return 0;
}

static int test_hard_temp_safety_net_and_warmup_insufficient(void)
{
    const fusion_params_t p = FUSION_PARAMS_DEFAULT;
    decide_state_t st;
    uint32_t fired = 0u;

    /* Warmup blocks normal risk escalation (risk=90 holds ST_NORMAL). */
    decide_init(&st);
    TEST_ASSERT_EQUAL_INT(ST_NORMAL,
                          decide_update(&st, &p, 0u, 90.0f, 30.0f, true,
                                        true, false, &fired));
    TEST_ASSERT_EQUAL_INT(ST_NORMAL,
                          decide_update(&st, &p, 2000u, 90.0f, 30.0f, true,
                                        true, false, &fired));

    /* Warmup + raw_temp >= 65.0 C x 2 overrides to ST_FIRE on 2nd report. */
    decide_init(&st);
    fired = 0u;
    TEST_ASSERT_EQUAL_INT(ST_NORMAL,
                          decide_update(&st, &p, 0u, 0.0f, 65.0f, true,
                                        true, false, &fired));
    TEST_ASSERT_EQUAL_INT(0, (int)(fired & FUSION_FIRED_HARD_TEMP));
    TEST_ASSERT_EQUAL_INT(ST_FIRE,
                          decide_update(&st, &p, 2000u, 0.0f, 65.0f, true,
                                        true, false, &fired));
    TEST_ASSERT((fired & FUSION_FIRED_HARD_TEMP) != 0u,
                "FUSION_FIRED_HARD_TEMP bit expected");

    /* Sustained >= 65 C must stay ST_FIRE past 60 s even if risk == 0. */
    TEST_ASSERT_EQUAL_INT(ST_FIRE,
                          decide_update(&st, &p, 70000u, 0.0f, 66.0f, true,
                                        false, false, &fired));
    TEST_ASSERT_EQUAL_INT(ST_FIRE, decide_tick(&st, &p, 130000u));

    /* Non-consecutive 65 -> 64.9 -> 65 and invalid temp_valid=false must NOT fire. */
    decide_init(&st);
    fired = 0u;
    TEST_ASSERT_EQUAL_INT(ST_NORMAL,
                          decide_update(&st, &p, 0u, 0.0f, 65.0f, true,
                                        false, false, &fired));
    TEST_ASSERT_EQUAL_INT(ST_NORMAL,
                          decide_update(&st, &p, 2000u, 0.0f, 64.9f, true,
                                        false, false, &fired));
    TEST_ASSERT_EQUAL_INT(ST_NORMAL,
                          decide_update(&st, &p, 4000u, 0.0f, 65.0f, true,
                                        false, false, &fired));
    TEST_ASSERT_EQUAL_INT(ST_NORMAL,
                          decide_update(&st, &p, 6000u, 0.0f, 80.0f, false,
                                        false, false, &fired));
    TEST_ASSERT_EQUAL_INT(0, (int)(fired & FUSION_FIRED_HARD_TEMP));

    /* Insufficient holds ST_CAUTION even with risk=90 or risk=0. */
    decide_init(&st);
    decide_update(&st, &p, 0u, 30.0f, 26.0f, true, false, false, NULL);
    decide_update(&st, &p, 2000u, 30.0f, 26.0f, true, false, false, NULL);
    TEST_ASSERT_EQUAL_INT(ST_CAUTION, st.state);
    TEST_ASSERT_EQUAL_INT(ST_CAUTION,
                          decide_update(&st, &p, 4000u, 90.0f, 30.0f, true,
                                        false, true, NULL));
    TEST_ASSERT_EQUAL_INT(ST_CAUTION,
                          decide_update(&st, &p, 6000u, 90.0f, 30.0f, true,
                                        false, true, NULL));
    TEST_ASSERT_EQUAL_INT(ST_CAUTION,
                          decide_update(&st, &p, 8000u, 0.0f, 25.0f, true,
                                        false, true, NULL));

    /* Insufficient holds ST_FIRE without starting/expiring latch. */
    decide_init(&st);
    decide_update(&st, &p, 0u, 85.0f, 30.0f, true, false, false, NULL);
    TEST_ASSERT_EQUAL_INT(ST_FIRE,
                          decide_update(&st, &p, 2000u, 85.0f, 30.0f, true,
                                        false, false, NULL));
    TEST_ASSERT_EQUAL_INT(ST_FIRE,
                          decide_update(&st, &p, 4000u, 0.0f, 25.0f, false,
                                        false, true, NULL));
    TEST_ASSERT_EQUAL_INT(ST_FIRE, decide_tick(&st, &p, 70000u));
    return 0;
}

static feat_t make_feat_vec(float t, float r, float s, float g, float fl, float h)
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

static int test_fuzzy_into_decide_scenarios(void)
{
    const fusion_params_t p = FUSION_PARAMS_DEFAULT;
    decide_state_t st;
    feat_t f;
    infer_out_t out;
    int i;

    /* VD B (Steam) -> risk 0.0 -> holds ST_NORMAL over 5 reports. */
    decide_init(&st);
    f = make_feat_vec(0.5f, 0.9f, 0.0f, 0.0f, 0.0f, 0.9f);
    for (i = 0; i < 5; i++) {
        float risk = INFER_FUZZY.infer(INFER_FUZZY.ctx, &f, &out);
        TEST_ASSERT_EQUAL_INT(ST_NORMAL,
                              decide_update(&st, &p, (uint32_t)(i * 2000u),
                                            risk, 32.0f, true,
                                            false, false, &out.fired));
    }

    /* VD C (Hairdryer) -> risk 30.0 -> caps at ST_CAUTION over 5 reports. */
    decide_init(&st);
    f = make_feat_vec(0.8f, 0.9f, 0.0f, 0.0f, 0.0f, 0.0f);
    for (i = 0; i < 5; i++) {
        float risk = INFER_FUZZY.infer(INFER_FUZZY.ctx, &f, &out);
        decide_update(&st, &p, (uint32_t)(i * 2000u),
                      risk, 40.0f, true, false, false, &out.fired);
    }
    TEST_ASSERT_EQUAL_INT(ST_CAUTION, st.state);

    /* VD A (Smoldering) -> risk 80.0 -> reaches ST_FIRE in 2 reports. */
    decide_init(&st);
    f = make_feat_vec(0.3f, 0.0f, 0.7f, 0.7f, 0.0f, 0.0f);
    for (i = 0; i < 2; i++) {
        float risk = INFER_FUZZY.infer(INFER_FUZZY.ctx, &f, &out);
        decide_update(&st, &p, (uint32_t)(i * 2000u),
                      risk, 31.0f, true, false, false, &out.fired);
    }
    TEST_ASSERT_EQUAL_INT(ST_FIRE, st.state);
    return 0;
}

int main(void)
{
    test_run("escalation_n_up_and_min_target",
             test_escalation_n_up_and_min_target);
    test_run("hysteresis_and_oscillation_rejection",
             test_hysteresis_and_oscillation_rejection);
    test_run("deescalation_n_down_one_level_at_a_time",
             test_deescalation_n_down_one_level_at_a_time);
    test_run("fire_latch_60s_and_gradual_stepdown",
             test_fire_latch_60s_and_gradual_stepdown);
    test_run("hard_temp_safety_net_and_warmup_insufficient",
             test_hard_temp_safety_net_and_warmup_insufficient);
    test_run("fuzzy_into_decide_scenarios", test_fuzzy_into_decide_scenarios);
    return test_summary();
}
