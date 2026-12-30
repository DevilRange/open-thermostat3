#include "wifi_library_double.h"

#include <freertos/queue.h>
#include <nvs.h>

#include <algorithm>
#include <cstring>
#include <string_view>

using ot3::test::wifi_library;

namespace ot3::test {

WifiLibrary& wifi_library() {
    static WifiLibrary instance;
    return instance;
}

}  // namespace ot3::test

namespace {

constexpr nvs_handle_t kWifiArea = 7;

esp_err_t note(const char* call) {
    wifi_library().calls.emplace_back(call);
    return ESP_OK;
}

/// The library does it whenever the mode is set and at its start.
void tell_number() {
    if (wifi_library().log_level >= ESP_LOG_INFO) {
        ++wifi_library().told_numbers;
    }
}

bool is_equal(const wifi_sta_config_t& one, const wifi_sta_config_t& other) {
    return std::ranges::equal(one.ssid, other.ssid) && std::ranges::equal(one.password, other.password) &&
           one.listen_interval == other.listen_interval;
}

}  // namespace

const char* const WIFI_EVENT = "WIFI_EVENT";
const char* const IP_EVENT = "IP_EVENT";

esp_err_t esp_wifi_set_storage(wifi_storage_t storage) {
    wifi_library().storage = storage;
    return ESP_OK;
}
esp_err_t esp_wifi_set_config(wifi_interface_t interface, wifi_config_t* config) {
    constexpr esp_err_t kConnecting = 0x3006;
    auto& library = wifi_library();
    if (interface == WIFI_IF_AP) {
        return note("set-up network");
    }
    if (library.is_connecting) {
        return kConnecting;
    }
    wifi_sta_config_t wanted = config->sta;
    if (wanted.listen_interval == 0) {
        wanted.listen_interval = 3;
    }
    if (is_equal(wanted, library.memory)) {
        return ESP_OK;
    }
    library.memory = wanted;
    if (library.storage == WIFI_STORAGE_FLASH) {
        ++library.writes;
        library.flash = library.loses_writes ? library.flash : wanted;
    }
    return ESP_OK;
}
esp_err_t esp_wifi_get_config(wifi_interface_t /*interface*/, wifi_config_t* config) {
    config->sta = wifi_library().memory;
    return ESP_OK;
}
esp_err_t esp_wifi_restore() {
    wifi_library().memory = wifi_library().flash = {.listen_interval = 3};
    return ESP_OK;
}

// The storage of the library. Lengths and names are those of its table.
esp_err_t nvs_open(const char* name, nvs_open_mode_t /*mode*/, nvs_handle_t* handle) {
    *handle = kWifiArea;
    return std::string_view(name) == "nvs.net80211" ? ESP_OK : ESP_ERR_NVS_NOT_FOUND;
}
void nvs_close(nvs_handle_t /*handle*/) {}
esp_err_t nvs_erase_all(nvs_handle_t /*handle*/) {
    wifi_library().flash = {.listen_interval = 3};
    return note("erase the stored network");
}
esp_err_t nvs_commit(nvs_handle_t /*handle*/) {
    return note("commit");
}
esp_err_t nvs_get_blob(nvs_handle_t /*handle*/, const char* key, void* value, std::size_t* size) {
    std::vector<std::uint8_t> entry;
    const wifi_sta_config_t& flash = wifi_library().flash;
    if (std::string_view(key) == "sta.ssid") {
        const auto* const end = std::ranges::find(flash.ssid, std::uint8_t{0});
        entry = {static_cast<std::uint8_t>(end - std::begin(flash.ssid)), 0, 0, 0};
        entry.insert(entry.end(), std::begin(flash.ssid), std::end(flash.ssid));
    } else if (std::string_view(key) == "sta.pswd") {
        entry.assign(std::begin(flash.password), std::end(flash.password));
        entry.push_back(0);
    } else {
        return ESP_ERR_NVS_NOT_FOUND;
    }
    if (*size < entry.size()) {
        return ESP_ERR_NVS_INVALID_LENGTH;
    }
    std::memcpy(value, entry.data(), entry.size());
    *size = entry.size();
    return ESP_OK;
}

esp_err_t esp_netif_init() {
    return note("network library");
}
esp_err_t esp_event_loop_create_default() {
    return note("events");
}
esp_netif_t* esp_netif_create_default_wifi_sta() {
    static int station = 0;
    void* const generic = &station;
    return static_cast<esp_netif_t*>(generic);
}
esp_netif_t* esp_netif_create_default_wifi_ap() {
    return esp_netif_create_default_wifi_sta();
}
esp_err_t esp_netif_set_hostname(esp_netif_t* /*interface*/, const char* /*name*/) {
    return ESP_OK;
}
esp_err_t esp_netif_get_ip_info(esp_netif_t* /*interface*/, esp_netif_ip_info_t* info) {
    info->ip.addr = wifi_library().address;
    return ESP_OK;
}
esp_err_t esp_event_handler_register(esp_event_base_t base, std::int32_t /*id*/, esp_event_handler_t handler,
                                     void* self) {
    (base == WIFI_EVENT ? wifi_library().on_wifi : wifi_library().on_address) = handler;
    wifi_library().listener = self;
    return ESP_OK;
}
esp_err_t esp_wifi_init(const wifi_init_config_t* config) {
    return note(config->nvs_enable != 0 ? "driver" : "driver without storage");
}
esp_err_t esp_wifi_set_ps(wifi_ps_type_t type) {
    return note(type == WIFI_PS_MIN_MODEM ? "saves power" : "saves no power");
}
void esp_log_level_set(const char* tag, esp_log_level_t level) {
    if (std::string_view(tag) == "wifi") {
        wifi_library().log_level = level;
    }
}
esp_log_level_t esp_log_level_get(const char* /*tag*/) {
    return wifi_library().log_level;
}
esp_err_t esp_wifi_set_mode(wifi_mode_t mode) {
    tell_number();
    return note(mode == WIFI_MODE_APSTA ? "station and set-up network" : "station");
}
esp_err_t esp_wifi_start() {
    tell_number();
    return note("start");
}
esp_err_t esp_wifi_connect() {
    return note("connect");
}
esp_err_t esp_wifi_disconnect() {
    return note("disconnect");
}
esp_err_t esp_wifi_scan_start(const wifi_scan_config_t* /*config*/, bool /*block*/) {
    return note("search");
}
esp_err_t esp_wifi_scan_get_ap_records(std::uint16_t* count, wifi_ap_record_t* records) {
    *count = 1;
    records[0] = {.ssid = "Home", .rssi = -61, .authmode = wifi_library().kind_around};
    return ESP_OK;
}
esp_err_t esp_wifi_clear_ap_list() {
    return ESP_OK;
}
esp_err_t esp_wifi_sta_get_ap_info(wifi_ap_record_t* record) {
    record->rssi = -61;
    return wifi_library().has_link ? ESP_OK : ESP_FAIL;
}

// FreeRTOS, one task only.
QueueHandle_t xQueueCreateStatic(UBaseType_t length, UBaseType_t item_size, std::uint8_t* memory,
                                 StaticQueue_t* queue) {
    *queue = {.memory = memory, .length = length, .item_size = item_size, .first = 0, .count = 0};
    return queue;
}
BaseType_t xQueueSend(QueueHandle_t queue, const void* item, TickType_t /*wait*/) {
    if (queue->count == queue->length) {
        return pdFALSE;
    }
    const std::size_t place = (queue->first + queue->count++) % queue->length;
    std::memcpy(queue->memory + place * queue->item_size, item, queue->item_size);
    return pdTRUE;
}
BaseType_t xQueueReceive(QueueHandle_t queue, void* item, TickType_t /*wait*/) {
    if (queue->count == 0) {
        return pdFALSE;
    }
    std::memcpy(item, queue->memory + queue->first * queue->item_size, queue->item_size);
    queue->first = (queue->first + 1) % queue->length;
    --queue->count;
    return pdTRUE;
}

const char* esp_err_to_name(esp_err_t /*error*/) {
    return "error";
}
