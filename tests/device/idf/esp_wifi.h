#pragma once
// Declared only, see esp_http_server.h.
#include <cstdint>

#include "esp_err.h"
#include "esp_event.h"
#include "esp_netif.h"
#define ESP_ERR_WIFI_SSID 0x300A
#define ESP_ERR_WIFI_PASSWORD 0x300B
struct wifi_init_config_t {
    int nvs_enable;
};
#define WIFI_INIT_CONFIG_DEFAULT() wifi_init_config_t{.nvs_enable = 1}
enum wifi_ps_type_t { WIFI_PS_NONE, WIFI_PS_MIN_MODEM };
enum wifi_storage_t { WIFI_STORAGE_FLASH, WIFI_STORAGE_RAM };
enum wifi_mode_t { WIFI_MODE_NULL, WIFI_MODE_STA, WIFI_MODE_AP, WIFI_MODE_APSTA };
enum wifi_interface_t { WIFI_IF_STA, WIFI_IF_AP };
enum wifi_auth_mode_t {
    WIFI_AUTH_OPEN,
    WIFI_AUTH_WEP,
    WIFI_AUTH_WPA_PSK,
    WIFI_AUTH_WPA2_PSK,
    WIFI_AUTH_WPA_WPA2_PSK,
    WIFI_AUTH_ENTERPRISE,
    WIFI_AUTH_WPA3_PSK,
    WIFI_AUTH_WPA2_WPA3_PSK,
    WIFI_AUTH_WAPI_PSK,
    WIFI_AUTH_OWE,
    WIFI_AUTH_WPA3_ENT_192,
    WIFI_AUTH_WPA3_EXT_PSK,
    WIFI_AUTH_WPA3_EXT_PSK_MIXED_MODE,
    WIFI_AUTH_DPP,
    WIFI_AUTH_WPA3_ENTERPRISE,
    WIFI_AUTH_WPA2_WPA3_ENTERPRISE,
    WIFI_AUTH_WPA_ENTERPRISE,
    WIFI_AUTH_MAX
};
struct wifi_sta_config_t {
    std::uint8_t ssid[32];
    std::uint8_t password[64];
    std::uint16_t listen_interval;
};
struct wifi_ap_config_t {
    std::uint8_t ssid[32];
    std::uint8_t password[64];
    std::uint8_t ssid_len;
    wifi_auth_mode_t authmode;
    std::uint8_t max_connection;
};
union wifi_config_t {
    wifi_ap_config_t ap;
    wifi_sta_config_t sta;
};
struct wifi_ap_record_t {
    std::uint8_t ssid[33];
    std::int8_t rssi;
    wifi_auth_mode_t authmode;
};
struct wifi_event_sta_disconnected_t {
    std::uint8_t reason;
};
struct wifi_event_sta_scan_done_t {
    std::uint32_t status;
};
struct wifi_scan_config_t;
enum wifi_event_t {
    WIFI_EVENT_SCAN_DONE = 1,
    WIFI_EVENT_STA_START,
    WIFI_EVENT_STA_CONNECTED = 4,
    WIFI_EVENT_STA_DISCONNECTED
};
extern const char* const WIFI_EVENT;
esp_netif_t* esp_netif_create_default_wifi_sta();
esp_netif_t* esp_netif_create_default_wifi_ap();
esp_err_t esp_wifi_init(const wifi_init_config_t* config);
esp_err_t esp_wifi_set_ps(wifi_ps_type_t type);
esp_err_t esp_wifi_set_storage(wifi_storage_t storage);
esp_err_t esp_wifi_set_mode(wifi_mode_t mode);
esp_err_t esp_wifi_set_config(wifi_interface_t interface, wifi_config_t* config);
esp_err_t esp_wifi_get_config(wifi_interface_t interface, wifi_config_t* config);
esp_err_t esp_wifi_start();
esp_err_t esp_wifi_connect();
esp_err_t esp_wifi_disconnect();
esp_err_t esp_wifi_restore();
esp_err_t esp_wifi_scan_start(const wifi_scan_config_t* config, bool block);
esp_err_t esp_wifi_scan_get_ap_records(std::uint16_t* count, wifi_ap_record_t* records);
esp_err_t esp_wifi_clear_ap_list();
esp_err_t esp_wifi_sta_get_ap_info(wifi_ap_record_t* record);
