#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_system.h"

#include "alarm_out.h"
#include "config.h"
#include "fusion_task.h"
#include "net_mqtt.h"
#include "uart_link.h"
#include "version.h"

static const char *TAG = "HST";

static void safe_boot_outputs(void)
{
    gpio_set_level(BUZZER_GPIO, 0);
    gpio_set_level(RGB_R_GPIO, 0);
    gpio_set_level(RGB_G_GPIO, 0);
    gpio_set_level(RGB_B_GPIO, 0);

    const gpio_config_t io = {
        .pin_bit_mask = SAFE_BOOT_GPIO_MASK,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io);
    gpio_set_level(BUZZER_GPIO, 0);
    gpio_set_level(RGB_R_GPIO, 0);
    gpio_set_level(RGB_G_GPIO, 0);
    gpio_set_level(RGB_B_GPIO, 0);
}

static void on_cloud_cmd(net_mqtt_cmd_t cmd)
{
    if (cmd == NET_CMD_MUTE) {
        alarm_out_mute();
        ESP_LOGI(TAG, "BU|HOST|CMD|MUTE");
    } else if (cmd == NET_CMD_TEST) {
        ESP_LOGI(TAG, "BU|HOST|CMD|TEST");
        (void)net_mqtt_publish_alarm(GW_ID, "WARNING",
                                     TEST_ALARM_RISK, TEST_ALARM_TEMP, TEST_ALARM_MQ2_MV, TEST_ALARM_HUM, TEST_ALARM_ECO2, TEST_ALARM_TVOC, TEST_ALARM_FLAME_MV);
    }
}

void app_main(void)
{
    safe_boot_outputs();

    ESP_LOGI(TAG, "firmware=%s", FW_NAME);
    ESP_LOGI(TAG, "version=%s", FW_VERSION);
    ESP_LOGI(TAG, "reset_reason=%d", (int)esp_reset_reason());

    const alarm_out_cfg_t acfg = {
        .rgb_r_gpio = RGB_R_GPIO,
        .rgb_g_gpio = RGB_G_GPIO,
        .rgb_b_gpio = RGB_B_GPIO,
        .buzzer_gpio = BUZZER_GPIO,
        .button_gpio = BUTTON_GPIO,
        .ledc_freq_hz = RGB_LEDC_FREQ_HZ,
        .yellow_r_duty = RGB_YELLOW_R_DUTY,
        .yellow_g_duty = RGB_YELLOW_G_DUTY,
        .max_duty = RGB_MAX_DUTY,
        .task_ms = ALARM_TASK_MS,
        .mute_s = MUTE_DEFAULT_S,
        .debounce_ms = BTN_DEBOUNCE_MS,
        .warn_beep_period_ms = ALARM_WARN_BEEP_PERIOD_MS,
        .warn_beep_on_ms = ALARM_WARN_BEEP_ON_MS,
        .fire_beep_half_ms = ALARM_FIRE_BEEP_HALF_MS,
        .warn_led_half_ms = ALARM_WARN_LED_HALF_MS,
        .fire_led_half_ms = ALARM_FIRE_LED_HALF_MS,
        .offline_led_half_ms = ALARM_OFFLINE_LED_HALF_MS,
        .task_stack = ALARM_TASK_STACK,
        .task_prio = ALARM_TASK_PRIO,
    };
    ESP_ERROR_CHECK(alarm_out_start(&acfg));
    ESP_ERROR_CHECK(uart_link_start());

    const net_mqtt_cfg_t mcfg = {
        .wifi_ssid = WIFI_SSID,
        .wifi_pass = WIFI_PASS,
        .mqtt_host = MQTT_HOST,
        .mqtt_port = (uint16_t)MQTT_PORT,
        .mqtt_user = MQTT_USER,
        .mqtt_pass = MQTT_PASS,
        .mqtt_client_id = MQTT_CLIENT_ID,
        .gw_id = GW_ID,
        .on_cmd = on_cloud_cmd,
    };
    esp_err_t net_err = net_mqtt_start(&mcfg);
    if (net_err != ESP_OK) {
        ESP_LOGW(TAG, "BU|HOST|NET_MQTT|FAIL|%s", esp_err_to_name(net_err));
    }

    ESP_ERROR_CHECK(fusion_task_start(FUSION_TASK_STACK, FUSION_TASK_PRIO, RPT_POLL_MS));
}
