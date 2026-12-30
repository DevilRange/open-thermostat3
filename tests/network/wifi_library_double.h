#pragma once

#include <esp_event.h>
#include <esp_log.h>
#include <esp_wifi.h>

#include <cstdint>
#include <string>
#include <vector>

namespace ot3::test {

/// ESP-IDF's closed Wi-Fi library with its storage, as far as WifiRadio needs it. What it does with the data of a
/// network was read in libnet80211.a of ESP-IDF 5.5.5 and has not been seen on hardware:
/// - Data that are equal to those in memory are answered with ESP_OK, and nothing is written, whatever the storage
///   holds (github.com/espressif/esp-idf/issues/19703).
/// - If one field differs, all of them are written.
/// - A listen interval of 0 becomes 3 before the comparison.
struct WifiLibrary {
    wifi_storage_t storage = WIFI_STORAGE_FLASH;
    wifi_sta_config_t memory{.listen_interval = 3};
    wifi_sta_config_t flash{.listen_interval = 3};
    unsigned writes = 0;
    bool is_connecting = false;                         ///< then it takes no data
    bool loses_writes = false;                          ///< a full or broken storage that is not reported
    wifi_auth_mode_t kind_around = WIFI_AUTH_WPA2_PSK;  ///< of the one network that a search finds
    bool has_link = false;
    std::uint32_t address = 0;
    std::vector<std::string> calls;
    esp_log_level_t log_level = ESP_LOG_INFO;  ///< of its own lines
    unsigned told_numbers = 0;                 ///< lines with the unit's number: "mode : sta (MAC) + softAP (MAC)"
    esp_event_handler_t on_wifi = nullptr;
    esp_event_handler_t on_address = nullptr;
    void* listener = nullptr;

    /// The unit starts again: only the storage stays.
    void restart() {
        const wifi_sta_config_t kept = flash;
        *this = {.memory = kept, .flash = kept};
    }
};
WifiLibrary& wifi_library();

}  // namespace ot3::test
