#pragma once
#include "esp_err.h"
#include "esp_partition.h"
extern "C" {  // as in ESP-IDF; device_moving wraps these names
esp_err_t nvs_flash_init();
esp_err_t nvs_flash_erase();
esp_err_t nvs_flash_init_partition_ptr(const esp_partition_t* partition);
esp_err_t nvs_flash_erase_partition_ptr(const esp_partition_t* partition);
}
