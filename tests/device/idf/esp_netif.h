#pragma once
#include <cstdint>

#include "esp_err.h"
struct esp_ip4_addr_t {
    std::uint32_t addr;
};
struct esp_netif_ip_info_t {
    esp_ip4_addr_t ip;
    esp_ip4_addr_t netmask;
    esp_ip4_addr_t gw;
};
struct ip_event_got_ip_t {
    int if_index;
    esp_netif_ip_info_t ip_info;
    bool ip_changed;
};
enum ip_event_t { IP_EVENT_STA_GOT_IP, IP_EVENT_STA_LOST_IP, IP_EVENT_ETH_GOT_IP = 4 };
extern const char* const IP_EVENT;
#define esp_ip4_addr1(address) static_cast<std::uint8_t>((address)->addr)
#define esp_ip4_addr2(address) static_cast<std::uint8_t>((address)->addr >> 8U)
#define esp_ip4_addr3(address) static_cast<std::uint8_t>((address)->addr >> 16U)
#define esp_ip4_addr4(address) static_cast<std::uint8_t>((address)->addr >> 24U)
struct esp_netif_t;
struct esp_netif_config_t {
    const char* name;
};
#define ESP_NETIF_DEFAULT_ETH() esp_netif_config_t{.name = "eth"}
esp_err_t esp_netif_init();
esp_netif_t* esp_netif_new(const esp_netif_config_t* config);
esp_err_t esp_netif_set_hostname(esp_netif_t* interface, const char* name);
esp_err_t esp_netif_get_ip_info(esp_netif_t* interface, esp_netif_ip_info_t* info);
esp_err_t esp_netif_attach(esp_netif_t* interface, void* driver);
