#ifndef NET_MQTT_H
#define NET_MQTT_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "proto_ndjson.h"

#define NET_MQTT_DEFAULT_GW "gw-01"
#define NET_MQTT_KEEPALIVE_S 30
#define NET_MQTT_ID_MAX 32
#define NET_MQTT_TOPIC_MAX 48
#define NET_MQTT_PAYLOAD_MAX 320
#define NET_MQTT_CMD_MAX 128
#define NET_MQTT_CMD_STR_MAX 16

typedef enum {
    NET_CMD_MUTE = 1,
    NET_CMD_TEST = 2
} net_mqtt_cmd_t;

typedef void (*net_mqtt_cmd_cb_t)(net_mqtt_cmd_t cmd);

typedef struct {
    const char *wifi_ssid;
    const char *wifi_pass;
    const char *mqtt_host;
    uint16_t mqtt_port;
    const char *mqtt_user;
    const char *mqtt_pass;
    const char *mqtt_client_id;
    const char *gw_id;
    net_mqtt_cmd_cb_t on_cmd;
} net_mqtt_cfg_t;

esp_err_t net_mqtt_start(const net_mqtt_cfg_t *cfg);
bool net_mqtt_connected(void);
esp_err_t net_mqtt_publish_telemetry(const rpt_t *r, float risk, const char *state_str);
esp_err_t net_mqtt_publish_alarm(const char *node_id, const char *state_str,
                                 float risk, float temp, float mq2_mv, float hum, float eco2, float tvoc, float flame_mv);

#endif /* NET_MQTT_H */
