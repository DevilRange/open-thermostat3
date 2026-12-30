#pragma once
#include <freertos/task.h>

#include "esp_err.h"
struct esp_task_wdt_config_t {
    std::uint32_t timeout_ms;
    std::uint32_t idle_core_mask;
    bool trigger_panic;
};
esp_err_t esp_task_wdt_reconfigure(const esp_task_wdt_config_t* config);
esp_err_t esp_task_wdt_add(TaskHandle_t task);
esp_err_t esp_task_wdt_delete(TaskHandle_t task);
esp_err_t esp_task_wdt_reset();
