#include "sensors.h"

#include <math.h>
#include <string.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "gas_sensor.h"
#include "shared_config.h"

#define SHT31_CONV_MS     16u
#define I2C_SCAN_MIN      0x08u
#define I2C_SCAN_MAX      0x77u
#define I2C_PROBE_MS      25
#define I2C_XFER_MS       100
#define I2C_GLITCH_CNT    7u
#define ADC_N_SAMPLES     16
#define ADC_RAW_MAX       4095
#define ADC_FULL_MV       3100

static const char *TAG = "SNS";
static sensors_cfg_t s_cfg;
static i2c_master_bus_handle_t s_i2c_bus;
static i2c_master_dev_handle_t s_sht_dev;
static adc_oneshot_unit_handle_t s_adc;
static adc_channel_t s_ch_mq2;
static adc_channel_t s_ch_flm;
static adc_cali_handle_t s_cali_mq2;
static adc_cali_handle_t s_cali_flm;
static bool s_started;
static bool s_gas_ever_read;
static uint16_t s_last_eco2;
static uint16_t s_last_tvoc;

static void wait_ms(uint32_t ms)
{
    TickType_t ticks = pdMS_TO_TICKS(ms);
    if (ticks == 0) {
        ticks = 1;
    }
    TickType_t last = xTaskGetTickCount();
    vTaskDelayUntil(&last, ticks); /* periodic */
}

static uint8_t sht31_crc8(const uint8_t *d, size_t n)
{
    uint8_t crc = 0xFFu;
    for (size_t i = 0; i < n; i++) {
        crc ^= d[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc & 0x80u) ? (uint8_t)((crc << 1) ^ 0x31u) : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

static void i2c_scan_bus(void)
{
    int found = 0;
    for (uint8_t addr = I2C_SCAN_MIN; addr <= I2C_SCAN_MAX; addr++) {
        if (i2c_master_probe(s_i2c_bus, addr, I2C_PROBE_MS) == ESP_OK) {
            ESP_LOGI(TAG, "BU|I2C|SCAN|found=0x%02x", addr);
            found++;
        }
    }
    ESP_LOGI(TAG, "BU|I2C|SCAN|count=%d", found);
}

static esp_err_t sht31_read(float *out_t, float *out_rh)
{
    if (s_sht_dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    const uint8_t cmd[2] = {0x24u, 0x00u};
    esp_err_t err = i2c_master_transmit(s_sht_dev, cmd, sizeof(cmd), I2C_XFER_MS);
    if (err != ESP_OK) {
        return err;
    }
    wait_ms(SHT31_CONV_MS);

    uint8_t buf[6] = {0};
    err = i2c_master_receive(s_sht_dev, buf, sizeof(buf), I2C_XFER_MS);
    if (err != ESP_OK) {
        return err;
    }
    if (sht31_crc8(&buf[0], 2) != buf[2] || sht31_crc8(&buf[3], 2) != buf[5]) {
        return ESP_ERR_INVALID_CRC;
    }

    uint16_t raw_t = (uint16_t)(((uint16_t)buf[0] << 8) | buf[1]);
    uint16_t raw_rh = (uint16_t)(((uint16_t)buf[3] << 8) | buf[4]);
    float t = -45.0f + 175.0f * ((float)raw_t / 65535.0f);
    float rh = 100.0f * ((float)raw_rh / 65535.0f);
    if (rh < 0.0f) rh = 0.0f;
    if (rh > 100.0f) rh = 100.0f;

    *out_t = t;
    *out_rh = rh;
    return ESP_OK;
}

static void init_adc_channel(adc_unit_t unit, int gpio, adc_channel_t *out_ch,
                             adc_cali_handle_t *out_cali)
{
    adc_unit_t mapped_unit = ADC_UNIT_1;
    ESP_ERROR_CHECK(adc_oneshot_io_to_channel(gpio, &mapped_unit, out_ch));
    if (mapped_unit != unit) {
        ESP_LOGW(TAG, "BU|ADC|UNIT_MISMATCH|gpio=%d|unit=%d", gpio, (int)mapped_unit);
    }

    const adc_oneshot_chan_cfg_t ccfg = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(s_adc, *out_ch, &ccfg));

#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    const adc_cali_curve_fitting_config_t cal_cfg = {
        .unit_id = unit,
        .chan = *out_ch,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    esp_err_t cerr = adc_cali_create_scheme_curve_fitting(&cal_cfg, out_cali);
    ESP_LOGI(TAG, "BU|ADC|CALI|gpio=%d|ch=%d|%s", gpio, (int)*out_ch, esp_err_to_name(cerr));
#else
    *out_cali = NULL;
#endif
}

static bool sample_adc_mv(adc_channel_t ch, adc_cali_handle_t cali, int *out_pin_mv,
                          float *out_mv, bool *out_fault)
{
    int sum = 0;
    int min_v = 0x7FFFFFFF;
    int max_v = -1;

    for (int i = 0; i < ADC_N_SAMPLES; i++) {
        int raw = 0;
        if (adc_oneshot_read(s_adc, ch, &raw) != ESP_OK) {
            *out_pin_mv = 0;
            *out_mv = 0.0f;
            *out_fault = true;
            return false;
        }
        sum += raw;
        if (raw < min_v) min_v = raw;
        if (raw > max_v) max_v = raw;
    }

    int avg_raw = (sum - min_v - max_v) / (ADC_N_SAMPLES - 2);
    int pin_mv = 0;
    if (cali == NULL || adc_cali_raw_to_voltage(cali, avg_raw, &pin_mv) != ESP_OK) {
        pin_mv = (avg_raw * ADC_FULL_MV) / ADC_RAW_MAX;
    }

    *out_pin_mv = pin_mv;
    *out_mv = (float)pin_mv * s_cfg.adc_div_ratio;
    *out_fault = (pin_mv < s_cfg.adc_fault_low_mv) || (pin_mv >= s_cfg.adc_fault_high_mv);
    return true;
}

esp_err_t sensors_init(const sensors_cfg_t *cfg)
{
    if (cfg == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_started) {
        return ESP_OK;
    }
    s_cfg = *cfg;

    const i2c_master_bus_config_t bcfg = {
        .i2c_port = GAS_I2C_PORT,
        .sda_io_num = s_cfg.i2c_sda_gpio,
        .scl_io_num = s_cfg.i2c_scl_gpio,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = I2C_GLITCH_CNT,
        .flags.enable_internal_pullup = s_cfg.i2c_internal_pullup ? 1u : 0u,
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&bcfg, &s_i2c_bus));

    /* Boot CRC-8 self-check per DEV_CODING_PLAN §4 S1-2: {0xBE, 0xEF} -> 0x92. */
    const uint8_t vec[2] = {0xBEu, 0xEFu};
    ESP_ERROR_CHECK((sht31_crc8(vec, sizeof(vec)) == 0x92u) ? ESP_OK : ESP_FAIL);

    i2c_scan_bus();

    const i2c_device_config_t sht_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = s_cfg.sht31_addr,
        .scl_speed_hz = s_cfg.i2c_freq_hz,
    };
    ESP_ERROR_CHECK(i2c_master_bus_add_device(s_i2c_bus, &sht_cfg, &s_sht_dev));
    esp_err_t sht_err = i2c_master_probe(s_i2c_bus, s_cfg.sht31_addr, I2C_PROBE_MS);
    ESP_LOGI(TAG, "BU|SHT31|INIT|%s", (sht_err == ESP_OK) ? "PASS" : esp_err_to_name(sht_err));

    esp_err_t gas_err = gas_init();
    ESP_LOGI(TAG, "BU|GAS|INIT|%s", (gas_err == ESP_OK) ? "PASS" : esp_err_to_name(gas_err));

    const adc_oneshot_unit_init_cfg_t ucfg = {
        .unit_id = ADC_UNIT_1,
        .ulp_mode = ADC_ULP_MODE_DISABLE,
    };
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&ucfg, &s_adc));
    init_adc_channel(ADC_UNIT_1, s_cfg.mq2_adc_gpio, &s_ch_mq2, &s_cali_mq2);
    init_adc_channel(ADC_UNIT_1, s_cfg.flame_adc_gpio, &s_ch_flm, &s_cali_flm);

    if (s_cfg.flame_do_gpio >= 0) {
        const gpio_config_t io = {
            .pin_bit_mask = (1ULL << (unsigned)s_cfg.flame_do_gpio),
            .mode = GPIO_MODE_INPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        ESP_ERROR_CHECK(gpio_config(&io));
    }

    s_started = true;
    return ESP_OK;
}

void sensors_read(node_snapshot_t *out, uint32_t seq)
{
    if (out == NULL || !s_started) {
        return;
    }

    memset(out, 0, sizeof(*out));
    int64_t now_us = esp_timer_get_time();
    out->t_ms = (uint32_t)(now_us / 1000LL);
    out->seq = seq;

    uint16_t flags = 0;
    float t = NAN;
    float rh = NAN;
    esp_err_t sht_err = sht31_read(&t, &rh);
    if (sht_err != ESP_OK) {
        flags |= NODE_FLAG_SHT_FAIL;
    }
    out->temp = t;
    out->hum = rh;

    uint16_t eco2 = 0;
    uint16_t tvoc = 0;
    bool gas_ready = false;
    esp_err_t gas_err = gas_read(&eco2, &tvoc, &gas_ready);
    if (sht_err == ESP_OK) {
        (void)gas_set_env(t, rh);
    }
    if (gas_err == ESP_OK && gas_ready) {
        s_last_eco2 = eco2;
        s_last_tvoc = tvoc;
        s_gas_ever_read = true;
    }
    out->eco2 = s_gas_ever_read ? s_last_eco2 : 0u;
    out->tvoc = s_gas_ever_read ? s_last_tvoc : 0u;
    if (gas_err != ESP_OK || !s_gas_ever_read || !gas_stable()) {
        flags |= NODE_FLAG_GAS_BAD;
    }

    int mq2_pin_mv = 0;
    int flm_pin_mv = 0;
    bool mq2_flt = false;
    bool flm_flt = false;
    (void)sample_adc_mv(s_ch_mq2, s_cali_mq2, &mq2_pin_mv, &out->mq2_mv, &mq2_flt);
    (void)sample_adc_mv(s_ch_flm, s_cali_flm, &flm_pin_mv, &out->flame_mv, &flm_flt);
    if (mq2_flt || flm_flt) {
        flags |= NODE_FLAG_ADC_FAULT;
    }

    int flm_do = 0;
    if (s_cfg.flame_do_gpio >= 0 &&
        gpio_get_level((gpio_num_t)s_cfg.flame_do_gpio) == s_cfg.flame_do_active_level) {
        flm_do = 1;
        flags |= NODE_FLAG_FLAME_DO;
    }

    if (now_us < (int64_t)s_cfg.mq2_warmup_ms * 1000LL) {
        flags |= NODE_FLAG_MQ2_WARM;
    }

    out->flame_do = false;
    out->prealert = false;
    out->flags = flags;

    ESP_LOGI(TAG,
             "BU|SNS|READ|seq=%lu|T=%.2f|RH=%.2f|eCO2=%u|TVOC=%u|"
             "MQ2=%.0f(pin=%d)|FLM=%.0f(pin=%d)|DO=%d|flags=0x%02x",
             (unsigned long)seq, (double)out->temp, (double)out->hum,
             (unsigned)out->eco2, (unsigned)out->tvoc,
             (double)out->mq2_mv, mq2_pin_mv, (double)out->flame_mv, flm_pin_mv,
             flm_do, (unsigned)flags);
}
