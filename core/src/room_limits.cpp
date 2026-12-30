#include "ot3/room_limits.h"

#include <algorithm>
#include <cstdint>
#include <variant>

#include "ot3/settings_table.h"

namespace ot3::settings {

float within_room_limits(const Settings& settings, float value_c) {
    const auto lowest_c = static_cast<float>(settings.get<Id::RoomSpMin>());
    const auto highest_c = static_cast<float>(settings.get<Id::RoomSpMax>());
    if (value_c < lowest_c) {
        return lowest_c;
    }
    return std::min(value_c, highest_c);
}

RoomLimits room_limits(const Settings& settings) {
    const std::uint8_t one = settings.get<Id::RoomSpMin>();
    const std::uint8_t other = settings.get<Id::RoomSpMax>();
    return {
        .lowest_c = static_cast<float>(std::min(one, other)),
        .highest_c = static_cast<float>(std::max(one, other)),
    };
}

float kept_within_room_limits(const Settings& settings, float value_c) {
    const RoomLimits limits = room_limits(settings);
    return std::min(std::max(value_c, limits.lowest_c), limits.highest_c);
}

bool is_target_too_high(const Settings& settings, float target_c) {
    constexpr float kHighestOnThePageC = 30.0F;  // of RoomSpMax itself; more only without the corrections
    return target_c > std::max(kHighestOnThePageC, room_limits(settings).highest_c);
}

float usable_target(const Settings& settings, float stored_c) {
    constexpr float kStandardC = std::get<float>(row_of(Id::RoomSp).standard);
    return is_target_too_high(settings, stored_c) ? kStandardC : stored_c;
}

float target_of_point(const Settings& settings, float point_c) {
    return kept_within_room_limits(settings, usable_target(settings, point_c));
}

bool are_room_limits_changed(const Settings& settings) {
    constexpr std::uint32_t kStart = 0;
    return settings.changed_since(Id::RoomSpMin, kStart) || settings.changed_since(Id::RoomSpMax, kStart);
}

}  // namespace ot3::settings
