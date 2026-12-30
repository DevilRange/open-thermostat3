#pragma once
// Declared only, see esp_http_server.h.
#include "esp_err.h"
#include "esp_event.h"
struct esp_eth_mac_t;
struct esp_eth_phy_t;
struct esp_eth_netif_glue;
struct eth_mac_config_t {
    int flags;
};
struct eth_phy_config_t {
    int address;
};
struct esp_eth_config_t {
    esp_eth_mac_t* mac;
    esp_eth_phy_t* phy;
};
using esp_eth_handle_t = void*;
enum eth_event_t { ETHERNET_EVENT_START, ETHERNET_EVENT_STOP, ETHERNET_EVENT_CONNECTED, ETHERNET_EVENT_DISCONNECTED };
extern const esp_event_base_t ETH_EVENT;
#define ETH_MAC_DEFAULT_CONFIG() \
    eth_mac_config_t {}
#define ETH_PHY_DEFAULT_CONFIG() \
    eth_phy_config_t {}
#define ETH_DEFAULT_CONFIG(emac, ephy) \
    esp_eth_config_t {                 \
        .mac = (emac), .phy = (ephy)   \
    }
esp_eth_mac_t* esp_eth_mac_new_openeth(const eth_mac_config_t* config);
esp_eth_phy_t* esp_eth_phy_new_dp83848(const eth_phy_config_t* config);
esp_err_t esp_eth_driver_install(const esp_eth_config_t* config, esp_eth_handle_t* driver);
esp_eth_netif_glue* esp_eth_new_netif_glue(esp_eth_handle_t driver);
esp_err_t esp_eth_start(esp_eth_handle_t driver);
esp_err_t esp_eth_stop(esp_eth_handle_t driver);
