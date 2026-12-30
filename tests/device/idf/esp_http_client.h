#pragma once
#include <esp_err.h>

#include <cstdint>
struct esp_transport_item_t;
using esp_http_client_handle_t = struct esp_http_client*;
struct esp_http_client_config_t {
    const char* url;
    int timeout_ms;
    bool disable_auto_redirect;
    int buffer_size;
    int buffer_size_tx;
    esp_transport_item_t* transport;  // only with CONFIG_ESP_HTTP_CLIENT_ENABLE_CUSTOM_TRANSPORT
};
esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t* config);
esp_err_t esp_http_client_open(esp_http_client_handle_t client, int write_len);
std::int64_t esp_http_client_fetch_headers(esp_http_client_handle_t client);
int esp_http_client_read(esp_http_client_handle_t client, char* buffer, int len);
bool esp_http_client_is_complete_data_received(esp_http_client_handle_t client);
int esp_http_client_get_status_code(esp_http_client_handle_t client);
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t client);
