#pragma once
#include <cstdint>

#include "esp_err.h"
esp_err_t esp_efuse_mac_get_default(std::uint8_t* address);
enum esp_mac_type_t { ESP_MAC_WIFI_STA };
esp_err_t esp_read_mac(std::uint8_t* mac, esp_mac_type_t type);
