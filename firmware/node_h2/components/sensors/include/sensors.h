#ifndef NODE_H2_SENSORS_H
#define NODE_H2_SENSORS_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "zb_node.h"

typedef struct {
    int i2c_sda_gpio;
    int i2c_scl_gpio;
    uint32_t i2c_freq_hz;
    bool i2c_internal_pullup;
    uint8_t sht31_addr;
    int mq2_adc_gpio;
    int flame_adc_gpio;
    int flame_do_gpio;
    int flame_do_active_level;
    float adc_div_ratio;
    uint32_t mq2_warmup_ms;
    int adc_fault_low_mv;
    int adc_fault_high_mv;
} sensors_cfg_t;

esp_err_t sensors_init(const sensors_cfg_t *cfg);
void sensors_read(node_snapshot_t *out, uint32_t seq);

#endif /* NODE_H2_SENSORS_H */
