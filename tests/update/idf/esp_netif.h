#pragma once
#include <cstdint>

#include "esp_err.h"

struct esp_netif_t {
    std::uint32_t address;
};
struct esp_ip4_addr_t {
    std::uint32_t addr;
};
struct esp_netif_ip_info_t {
    esp_ip4_addr_t ip;
};

esp_netif_t* esp_netif_get_default_netif();
esp_err_t esp_netif_get_ip_info(esp_netif_t* interface, esp_netif_ip_info_t* info);
