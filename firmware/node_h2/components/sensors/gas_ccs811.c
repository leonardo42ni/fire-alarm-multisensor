#include "gas_sensor.h"

#include <stddef.h>

#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define REG_STATUS      0x00u
#define REG_MEAS_MODE   0x01u
#define REG_ALG_RESULT  0x02u
#define REG_ENV_DATA    0x05u
#define REG_HW_ID       0x20u
#define REG_APP_START   0xF4u
#define REG_SW_RESET    0xFFu

#define ST_ERROR        0x01u
#define ST_DATA_READY   0x08u
#define ST_APP_VALID    0x10u
#define ST_FW_MODE      0x80u
#define ERR_MAX_RESIST  0x08u

#define I2C_XFER_MS     100
#define ENV_T_MIN       (-25.0f)
#define ENV_T_MAX       50.0f
#define ENV_RH_MIN      0.0f
#define ENV_RH_MAX      100.0f

static const char *TAG = "GAS";
static i2c_master_dev_handle_t s_dev;
static bool s_ok;
static int64_t s_ready_since_us;
static int64_t s_last_try_us;
static int64_t s_last_env_us;

static void wait_ms(uint32_t ms)
{
    TickType_t ticks = pdMS_TO_TICKS(ms);
    if (ticks == 0) {
        ticks = 1;
    }
    TickType_t last = xTaskGetTickCount();
    vTaskDelayUntil(&last, ticks); /* periodic */
}

static esp_err_t reg_read(uint8_t reg, uint8_t *buf, size_t len)
{
    return i2c_master_transmit_receive(s_dev, &reg, 1, buf, len, I2C_XFER_MS);
}

esp_err_t gas_init(void)
{
    i2c_master_bus_handle_t bus = NULL;
    esp_err_t err = i2c_master_get_bus_handle(GAS_I2C_PORT, &bus);
    if (err != ESP_OK || bus == NULL) {
        s_ok = false;
        return (err != ESP_OK) ? err : ESP_ERR_INVALID_STATE;
    }

    s_last_try_us = esp_timer_get_time();
    err = i2c_master_probe(bus, (uint16_t)GAS_CCS811_ADDR, I2C_XFER_MS);
    if (err != ESP_OK) {
        s_ok = false;
        ESP_LOGW(TAG, "BU|CCS811|PROBE|FAIL|%s", esp_err_to_name(err));
        return err;
    }

    if (s_dev == NULL) {
        const i2c_device_config_t dcfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = (uint16_t)GAS_CCS811_ADDR,
            .scl_speed_hz = GAS_I2C_FREQ_HZ,
            .scl_wait_us = GAS_I2C_WAIT_US,
        };
        err = i2c_master_bus_add_device(bus, &dcfg, &s_dev);
        if (err != ESP_OK) {
            s_ok = false;
            return err;
        }
    }

    uint8_t hw_id = 0;
    err = reg_read(REG_HW_ID, &hw_id, 1);
    if (err != ESP_OK || hw_id != (uint8_t)GAS_CCS811_HW_ID) {
        s_ok = false;
        ESP_LOGW(TAG, "BU|CCS811|HW_ID|FAIL|id=0x%02x|%s", hw_id, esp_err_to_name(err));
        return (err != ESP_OK) ? err : ESP_ERR_INVALID_RESPONSE;
    }
    ESP_LOGI(TAG, "BU|CCS811|HW_ID|0x%02x", hw_id);

    const uint8_t sw_reset[5] = {REG_SW_RESET, 0x11u, 0xE5u, 0x72u, 0x8Au};
    err = i2c_master_transmit(s_dev, sw_reset, sizeof(sw_reset), I2C_XFER_MS);
    if (err != ESP_OK) {
        s_ok = false;
        return err;
    }
    wait_ms(GAS_RESET_WAIT_MS);

    uint8_t st = 0;
    err = reg_read(REG_STATUS, &st, 1);
    if (err != ESP_OK || (st & ST_APP_VALID) == 0u) {
        s_ok = false;
        ESP_LOGW(TAG, "BU|CCS811|APP_VALID|FAIL|st=0x%02x", st);
        return (err != ESP_OK) ? err : ESP_FAIL;
    }

    const uint8_t app_start = REG_APP_START;
    err = i2c_master_transmit(s_dev, &app_start, 1, I2C_XFER_MS);
    if (err != ESP_OK) {
        s_ok = false;
        return err;
    }
    wait_ms(GAS_RESET_WAIT_MS);

    err = reg_read(REG_STATUS, &st, 1);
    if (err != ESP_OK || (st & ST_FW_MODE) == 0u) {
        s_ok = false;
        ESP_LOGW(TAG, "BU|CCS811|FW_MODE|FAIL|st=0x%02x", st);
        return (err != ESP_OK) ? err : ESP_FAIL;
    }

    const uint8_t meas[2] = {REG_MEAS_MODE, (uint8_t)GAS_CCS811_MEAS_MODE};
    err = i2c_master_transmit(s_dev, meas, sizeof(meas), I2C_XFER_MS);
    if (err != ESP_OK) {
        s_ok = false;
        return err;
    }

    s_ready_since_us = esp_timer_get_time();
    s_last_env_us = 0;
    s_ok = true;
    ESP_LOGI(TAG, "BU|CCS811|INIT|PASS");
    return ESP_OK;
}

esp_err_t gas_set_env(float t_c, float rh)
{
    if (!s_ok || s_dev == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    int64_t now = esp_timer_get_time();
    if (s_last_env_us != 0 && (now - s_last_env_us) < (int64_t)GAS_ENV_UPDATE_MS * 1000LL) {
        return ESP_OK;
    }
    if (t_c < ENV_T_MIN) t_c = ENV_T_MIN;
    if (t_c > ENV_T_MAX) t_c = ENV_T_MAX;
    if (rh < ENV_RH_MIN) rh = ENV_RH_MIN;
    if (rh > ENV_RH_MAX) rh = ENV_RH_MAX;

    uint16_t rh_raw = (uint16_t)(rh * 512.0f + 0.5f);
    uint16_t t_raw = (uint16_t)((t_c + 25.0f) * 512.0f + 0.5f);
    uint8_t pkt[5] = {
        REG_ENV_DATA,
        (uint8_t)(rh_raw >> 8),
        (uint8_t)(rh_raw & 0xFFu),
        (uint8_t)(t_raw >> 8),
        (uint8_t)(t_raw & 0xFFu),
    };
    esp_err_t err = i2c_master_transmit(s_dev, pkt, sizeof(pkt), I2C_XFER_MS);
    if (err == ESP_OK) {
        s_last_env_us = now;
    }
    return err;
}

esp_err_t gas_read(uint16_t *eco2, uint16_t *tvoc, bool *ready)
{
    if (eco2 == NULL || tvoc == NULL || ready == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    *ready = false;

    if (!s_ok) {
        int64_t now = esp_timer_get_time();
        if (now - s_last_try_us >= (int64_t)GAS_RETRY_BACKOFF_MS * 1000LL) {
            (void)gas_init();
        }
        if (!s_ok) {
            return ESP_ERR_INVALID_STATE;
        }
    }

    uint8_t raw[8] = {0};
    esp_err_t err = reg_read(REG_ALG_RESULT, raw, sizeof(raw));
    if (err != ESP_OK) {
        s_ok = false;
        return err;
    }

    uint8_t st = raw[4];
    uint8_t eid = raw[5];
    if ((st & ST_ERROR) != 0u) {
        ESP_LOGW(TAG, "BU|CCS811|ERR|st=0x%02x|id=0x%02x", st, eid);
        if ((st & ST_FW_MODE) == 0u || (eid & ERR_MAX_RESIST) != 0u) {
            s_ok = false;
        }
        return ESP_FAIL;
    }
    if ((st & ST_DATA_READY) == 0u) {
        return ESP_OK;
    }

    *eco2 = (uint16_t)(((uint16_t)raw[0] << 8) | raw[1]);
    *tvoc = (uint16_t)(((uint16_t)raw[2] << 8) | raw[3]);
    *ready = true;
    return ESP_OK;
}

bool gas_stable(void)
{
    if (!s_ok) {
        return false;
    }
    return (esp_timer_get_time() - s_ready_since_us) >= (int64_t)GAS_STABLE_MS * 1000LL;
}
