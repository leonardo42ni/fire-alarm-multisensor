#include "alarm_out.h"

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/task.h"

#define ALARM_US_PER_MS 1000LL
#define ALARM_MS_PER_SEC 1000u

static const char *TAG = "ALM";

static alarm_out_cfg_t s_cfg;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static alarm_state_t s_state = ALARM_WARMUP;
static bool s_started;
static bool s_muted;
static uint32_t s_mute_until_ms;
static int s_mute_sev;

static uint32_t now_uptime_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / ALARM_US_PER_MS);
}

static int state_severity(alarm_state_t st)
{
    if (st == ALARM_FIRE) return 4;
    if (st == ALARM_WARNING) return 3;
    if (st == ALARM_CAUTION) return 2;
    return 1;
}

static const char *state_label(alarm_state_t st)
{
    static const char *const k_names[] = {
        "WARMUP", "NORMAL", "CAUTION", "WARNING", "FIRE", "NODE_OFFLINE"
    };
    return ((unsigned)st <= (unsigned)ALARM_NODE_OFFLINE) ? k_names[st] : "UNKNOWN";
}

static void apply_rgb(uint32_t r, uint32_t g, uint32_t b,
                      uint32_t *lr, uint32_t *lg, uint32_t *lb)
{
    const uint32_t want[3] = { r, g, b };
    uint32_t *prev[3] = { lr, lg, lb };
    const ledc_channel_t ch[3] = { LEDC_CHANNEL_0, LEDC_CHANNEL_1, LEDC_CHANNEL_2 };

    for (int i = 0; i < 3; i++) {
        if (want[i] != *prev[i]) {
            (void)ledc_set_duty(LEDC_LOW_SPEED_MODE, ch[i], want[i]);
            (void)ledc_update_duty(LEDC_LOW_SPEED_MODE, ch[i]);
            *prev[i] = want[i];
        }
    }
}

static void compute_outputs(alarm_state_t st, bool muted, uint32_t now_ms,
                            uint32_t *r, uint32_t *g, uint32_t *b, int *buz)
{
    *r = 0u;
    *g = 0u;
    *b = 0u;
    *buz = 0;
    if (muted) return;

    switch (st) {
    case ALARM_WARMUP:
        *b = s_cfg.max_duty;
        break;
    case ALARM_NORMAL:
        *g = s_cfg.max_duty;
        break;
    case ALARM_CAUTION:
        *r = s_cfg.yellow_r_duty;
        *g = s_cfg.yellow_g_duty;
        break;
    case ALARM_WARNING:
        if (((now_ms / s_cfg.warn_led_half_ms) & 1u) == 0u) {
            *r = s_cfg.yellow_r_duty;
            *g = s_cfg.yellow_g_duty;
        }
        *buz = ((now_ms % s_cfg.warn_beep_period_ms) < s_cfg.warn_beep_on_ms) ? 1 : 0;
        break;
    case ALARM_FIRE:
        if (((now_ms / s_cfg.fire_led_half_ms) & 1u) == 0u) *r = s_cfg.max_duty;
        *buz = (((now_ms / s_cfg.fire_beep_half_ms) & 1u) == 0u) ? 1 : 0;
        break;
    case ALARM_NODE_OFFLINE:
        if (((now_ms / s_cfg.offline_led_half_ms) & 1u) == 0u) *b = s_cfg.max_duty;
        break;
    default:
        break;
    }
}

static void alarm_task(void *arg)
{
    (void)arg;
    TickType_t last_wake = xTaskGetTickCount();
    bool was_down = false;
    bool btn_armed = false;
    uint32_t press_ms = 0;
    uint32_t lr = UINT32_MAX, lg = UINT32_MAX, lb = UINT32_MAX;
    int lbuz = -1;
    int prev_st = -1;
    int prev_muted = -1;

    for (;;) {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(s_cfg.task_ms)); /* periodic */
        uint32_t now_ms = now_uptime_ms();

        bool raw_down = (gpio_get_level((gpio_num_t)s_cfg.button_gpio) == 0);
        bool toggle_mute = false;
        if (raw_down) {
            if (!was_down) {
                was_down = true;
                press_ms = now_ms;
            } else if ((uint32_t)(now_ms - press_ms) >= s_cfg.debounce_ms) {
                btn_armed = true;
            }
        } else {
            if (btn_armed) toggle_mute = true;
            was_down = false;
            btn_armed = false;
        }

        bool log_btn = false;
        bool log_timeout = false;
        alarm_state_t st;
        bool muted;

        taskENTER_CRITICAL(&s_mux);
        if (s_muted && (int32_t)(now_ms - s_mute_until_ms) >= 0) {
            s_muted = false;
            log_timeout = true;
        }
        if (toggle_mute) {
            s_muted = !s_muted;
            if (s_muted) {
                s_mute_until_ms = now_ms + s_cfg.mute_s * ALARM_MS_PER_SEC;
                s_mute_sev = state_severity(s_state);
            }
            log_btn = true;
        }
        st = s_state;
        muted = s_muted;
        taskEXIT_CRITICAL(&s_mux);

        if (log_timeout) ESP_LOGI(TAG, "BU|ALARM|UNMUTE|reason=timeout");
        if (log_btn) ESP_LOGI(TAG, "BU|ALARM|MUTE|src=btn|muted=%d", (int)muted);
        if ((int)st != prev_st || (int)muted != prev_muted) {
            ESP_LOGI(TAG, "BU|ALARM|STATE|%s|muted=%d", state_label(st), (int)muted);
            prev_st = (int)st;
            prev_muted = (int)muted;
        }

        uint32_t r, g, b;
        int buz;
        compute_outputs(st, muted, now_ms, &r, &g, &b, &buz);
        apply_rgb(r, g, b, &lr, &lg, &lb);
        if (buz != lbuz) {
            (void)gpio_set_level((gpio_num_t)s_cfg.buzzer_gpio, (uint32_t)buz);
            lbuz = buz;
        }
    }
}

esp_err_t alarm_out_start(const alarm_out_cfg_t *cfg)
{
    if (cfg == NULL) return ESP_ERR_INVALID_ARG;
    if (s_started) return ESP_ERR_INVALID_STATE;
    s_cfg = *cfg;

    const gpio_config_t buz_io = {
        .pin_bit_mask = (1ULL << (unsigned)cfg->buzzer_gpio),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&buz_io);
    if (err != ESP_OK) return err;
    err = gpio_set_level((gpio_num_t)cfg->buzzer_gpio, 0);
    if (err != ESP_OK) return err;

    const gpio_config_t btn_io = {
        .pin_bit_mask = (1ULL << (unsigned)cfg->button_gpio),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    err = gpio_config(&btn_io);
    if (err != ESP_OK) return err;

    const ledc_timer_config_t tcfg = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_8_BIT,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = cfg->ledc_freq_hz,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    err = ledc_timer_config(&tcfg);
    if (err != ESP_OK) return err;

    const int gpios[3] = { cfg->rgb_r_gpio, cfg->rgb_g_gpio, cfg->rgb_b_gpio };
    const ledc_channel_t ch[3] = { LEDC_CHANNEL_0, LEDC_CHANNEL_1, LEDC_CHANNEL_2 };
    for (int i = 0; i < 3; i++) {
        const ledc_channel_config_t ccfg = {
            .gpio_num = gpios[i],
            .speed_mode = LEDC_LOW_SPEED_MODE,
            .channel = ch[i],
            .intr_type = LEDC_INTR_DISABLE,
            .timer_sel = LEDC_TIMER_0,
            .duty = 0,
            .hpoint = 0,
        };
        err = ledc_channel_config(&ccfg);
        if (err != ESP_OK) return err;
    }

    if (xTaskCreate(alarm_task, "alarm_out", cfg->task_stack, NULL, cfg->task_prio, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    s_started = true;
    ESP_LOGI(TAG, "BU|ALARM|START|R=%d|G=%d|B=%d|BUZ=%d|BTN=%d",
             cfg->rgb_r_gpio, cfg->rgb_g_gpio, cfg->rgb_b_gpio, cfg->buzzer_gpio, cfg->button_gpio);
    return ESP_OK;
}

void alarm_out_set_state(alarm_state_t st)
{
    if (!s_started) return;
    bool unmuted = false;

    taskENTER_CRITICAL(&s_mux);
    s_state = st;
    if (s_muted && state_severity(st) > s_mute_sev) {
        s_muted = false;
        unmuted = true;
    }
    taskEXIT_CRITICAL(&s_mux);

    if (unmuted) ESP_LOGI(TAG, "BU|ALARM|UNMUTE|reason=escalate");
}

void alarm_out_mute(void)
{
    if (!s_started) return;
    uint32_t now_ms = now_uptime_ms();

    taskENTER_CRITICAL(&s_mux);
    s_muted = true;
    s_mute_until_ms = now_ms + s_cfg.mute_s * ALARM_MS_PER_SEC;
    s_mute_sev = state_severity(s_state);
    taskEXIT_CRITICAL(&s_mux);

    ESP_LOGI(TAG, "BU|ALARM|MUTE|src=remote|sec=%lu", (unsigned long)s_cfg.mute_s);
}

bool alarm_out_is_muted(void)
{
    bool muted;
    taskENTER_CRITICAL(&s_mux);
    muted = s_muted;
    taskEXIT_CRITICAL(&s_mux);
    return muted;
}
