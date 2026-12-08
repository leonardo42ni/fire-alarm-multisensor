#ifndef FUSION_TASK_H
#define FUSION_TASK_H

#include <stdint.h>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"

esp_err_t fusion_task_start(uint32_t stack_size, UBaseType_t prio, uint32_t poll_ms);

#endif /* FUSION_TASK_H */
