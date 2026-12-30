#pragma once
// Declared only, see esp_http_server.h.
#include <cstddef>
#include <cstdint>

#include "esp_err.h"
struct mdns_txt_item_t {
    const char* key;
    const char* value;
};
esp_err_t mdns_init();
esp_err_t mdns_hostname_set(const char* name);
esp_err_t mdns_instance_name_set(const char* name);
esp_err_t mdns_service_add(const char* instance, const char* type, const char* protocol, std::uint16_t port,
                           mdns_txt_item_t* texts, std::size_t count);
