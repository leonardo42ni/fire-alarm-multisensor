#ifndef NODE_H2_GAS_SENSOR_H
#define NODE_H2_GAS_SENSOR_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "shared_config.h"

#ifndef GAS_I2C_PORT
#define GAS_I2C_PORT I2C_NUM_0
#endif
#ifndef GAS_CCS811_ADDR
#define GAS_CCS811_ADDR 0x5Au
#endif
#ifndef GAS_CCS811_HW_ID
#define GAS_CCS811_HW_ID 0x81u
#endif
#ifndef GAS_CCS811_MEAS_MODE
#define GAS_CCS811_MEAS_MODE 0x10u
#endif
#ifndef GAS_I2C_FREQ_HZ
#define GAS_I2C_FREQ_HZ 100000u
#endif
#ifndef GAS_I2C_WAIT_US
#define GAS_I2C_WAIT_US 20000u
#endif
#ifndef GAS_RETRY_BACKOFF_MS
#define GAS_RETRY_BACKOFF_MS 5000u
#endif
#ifndef GAS_RESET_WAIT_MS
#define GAS_RESET_WAIT_MS 100u
#endif
#ifndef GAS_ENV_UPDATE_MS
#define GAS_ENV_UPDATE_MS 60000u
#endif
#ifndef GAS_STABLE_MS
#if BENCH_MODE
#define GAS_STABLE_MS (2u * 60u * 1000u)
#else
#define GAS_STABLE_MS (20u * 60u * 1000u)
#endif
#endif

esp_err_t gas_init(void);
esp_err_t gas_set_env(float t_c, float rh);
esp_err_t gas_read(uint16_t *eco2, uint16_t *tvoc, bool *ready);
bool      gas_stable(void);

#endif /* NODE_H2_GAS_SENSOR_H */
