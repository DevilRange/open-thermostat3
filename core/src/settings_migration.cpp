#include "ot3/settings_migration.h"

#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>

namespace ot3::settings {

void move_floor_mode(Storage& storage) {
    constexpr std::string_view kFloorTemperature = "floorModeTemp";
    storage.erase("floorModeHi");
    storage.erase("floorModeLo");
    if (const std::optional<float> floor_c = read_number<float>(storage, kFloorTemperature)) {
        // If it cannot be written, the old entry stays for the next start.
        if (write_number(storage, row_of(Id::ChMin).key, std::isnan(*floor_c) ? 0.0F : *floor_c)) {
            storage.erase(kFloorTemperature);
        }
    }
}

void choose_topics(Settings& settings, Storage& storage) {
    constexpr std::string_view kKey = row_of(Id::MqttIdTopics).key;
    const std::uint8_t with_id = settings.get<Id::MqttIp>().empty() ? 1 : 0;
    static_cast<void>(write_number(storage, kKey, with_id));           // if it fails, the next start does it again
    static_cast<void>(settings.load(Id::MqttIdTopics, with_id != 0));  // cannot fail: it is a flag
}

}  // namespace ot3::settings
