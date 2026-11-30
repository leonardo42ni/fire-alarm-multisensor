#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_task_wdt.h"
#include "nvs_flash.h"

#include "config.h"
#include "sensors.h"
#include "version.h"
#include "zb_node.h"

static const char *TAG = "SNS";

static esp_err_t nvs_init_safe(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS init failed: %s, erasing", esp_err_to_name(err));
        err = nvs_flash_erase();
        if (err != ESP_OK) {
            return err;
        }
        err = nvs_flash_init();
    }
    return err;
}

static void sensor_task(void *arg)
{
    (void)arg;
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));
    TickType_t last = xTaskGetTickCount();
    uint32_t seq = 0;

    for (;;) {
        vTaskDelayUntil(&last, pdMS_TO_TICKS(REPORT_MS)); /* periodic */
        esp_err_t wdt_err = esp_task_wdt_reset();
        if (wdt_err != ESP_OK) {
            ESP_LOGW(TAG, "TWDT reset failed: %s", esp_err_to_name(wdt_err));
        }

        node_snapshot_t snap;
        sensors_read(&snap, ++seq);
        if (!zb_node_joined()) {
            continue;
        }
        esp_err_t err = zb_node_publish(&snap);
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
            ESP_LOGW(TAG, "BU|ZB_SEND|FAIL|%s", esp_err_to_name(err));
        }
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "firmware=%s", FW_NAME);
    ESP_LOGI(TAG, "version=%s", FW_VERSION);
    ESP_LOGI(TAG, "reset_reason=%d", (int)esp_reset_reason());
    ESP_ERROR_CHECK(nvs_init_safe());

    const sensors_cfg_t scfg = {
        .i2c_sda_gpio = I2C_SDA_GPIO,
        .i2c_scl_gpio = I2C_SCL_GPIO,
        .i2c_freq_hz = I2C_FREQ_HZ,
        .i2c_internal_pullup = (I2C_INTERNAL_PULLUP != 0),
        .sht31_addr = SHT31_ADDR,
        .mq2_adc_gpio = MQ2_ADC_GPIO,
        .flame_adc_gpio = FLAME_ADC_GPIO,
        .flame_do_gpio = FLAME_DO_GPIO,
        .flame_do_active_level = FLAME_DO_ACTIVE_LEVEL,
        .adc_div_ratio = ADC_DIV_RATIO,
        .mq2_warmup_ms = MQ2_WARMUP_MS,
        .adc_fault_low_mv = ADC_FAULT_LOW_MV,
        .adc_fault_high_mv = ADC_FAULT_HIGH_MV,
    };
    esp_err_t serr = sensors_init(&scfg);
    if (serr != ESP_OK) {
        ESP_LOGW(TAG, "BU|SNS|INIT|WARN|%s", esp_err_to_name(serr));
    }

    ESP_ERROR_CHECK(zb_node_start());
    BaseType_t ok = xTaskCreate(sensor_task, "sensor_task", REPORT_TASK_STACK, NULL,
                                ZB_TASK_PRIO - 1, NULL);
    ESP_ERROR_CHECK(ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
}
