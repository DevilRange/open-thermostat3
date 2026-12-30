#include "own_area.h"

#include <esp_err.h>
#include <esp_log.h>
#include <esp_partition.h>
#include <nvs.h>
#include <nvs_flash.h>

#include <algorithm>
#include <cstdint>

namespace ot3::app::own_area {
namespace {

constexpr const char* kTag = "settings";
/// Of 256 KB. NVS keeps a table in memory for every page of 4 KB, so we use as much as the original has.
/// Must never grow in a later version: an older one that finds more pages than these can take them for unusable and
/// erase all of our settings.
constexpr std::uint32_t kUsedBytes = 20 * 1024;

/// The errors for which ESP-IDF asks to erase: another use has left no free page, or pages of a newer version. NVS
/// erases other rubbish by itself.
bool is_unusable(esp_err_t result) {
    return result == ESP_ERR_NVS_NO_FREE_PAGES || result == ESP_ERR_NVS_NEW_VERSION_FOUND;
}

}  // namespace

bool start() {
    const esp_partition_t* const whole =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, kPartition);
    if (whole == nullptr) {
        ESP_LOGE(kTag, "no partition %s: settings of our own cannot be saved", kPartition);
        return false;
    }
    static esp_partition_t used;  // NVS keeps a pointer to it
    used = *whole;
    used.size = std::min(whole->size, kUsedBytes);
    esp_err_t result = nvs_flash_init_partition_ptr(&used);
    if (is_unusable(result)) {
        ESP_LOGW(kTag, "partition %s is erased: %s", kPartition, esp_err_to_name(result));
        result = nvs_flash_erase_partition_ptr(&used);
        if (result == ESP_OK) {
            result = nvs_flash_init_partition_ptr(&used);
        }
    }
    if (result != ESP_OK) {
        ESP_LOGE(kTag, "partition %s: %s, settings of our own cannot be saved", kPartition, esp_err_to_name(result));
    }
    return result == ESP_OK;
}

}  // namespace ot3::app::own_area
