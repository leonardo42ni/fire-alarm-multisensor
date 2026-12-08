#ifndef ALARM_OUT_H
#define ALARM_OUT_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"

typedef enum {
    ALARM_WARMUP = 0,
    ALARM_NORMAL,
    ALARM_CAUTION,
    ALARM_WARNING,
    ALARM_FIRE,
    ALARM_NODE_OFFLINE
} alarm_state_t;

typedef struct {
    int         rgb_r_gpio;
    int         rgb_g_gpio;
    int         rgb_b_gpio;
    int         buzzer_gpio;
    int         button_gpio;
    uint32_t    ledc_freq_hz;
    uint32_t    yellow_r_duty;
    uint32_t    yellow_g_duty;
    uint32_t    max_duty;
    uint32_t    task_ms;
    uint32_t    mute_s;
    uint32_t    debounce_ms;
    uint32_t    warn_beep_period_ms;
    uint32_t    warn_beep_on_ms;
    uint32_t    fire_beep_half_ms;
    uint32_t    warn_led_half_ms;
    uint32_t    fire_led_half_ms;
    uint32_t    offline_led_half_ms;
    uint32_t    task_stack;
    UBaseType_t task_prio;
} alarm_out_cfg_t;

esp_err_t alarm_out_start(const alarm_out_cfg_t *cfg);
void      alarm_out_set_state(alarm_state_t st);
void      alarm_out_mute(void);
bool      alarm_out_is_muted(void);

#endif /* ALARM_OUT_H */
