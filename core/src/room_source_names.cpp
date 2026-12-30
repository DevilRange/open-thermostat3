#include "ot3/room_source_names.h"

#include <cstdint>
#include <span>

namespace ot3::settings {

std::string_view room_source_name(const Settings& settings) {
    const auto source = static_cast<std::uint32_t>(settings.get<Id::TempSource>());
    return source < kRoomSourceNames.size() ? std::span(kRoomSourceNames)[source] : kRoomSourceNames.front();
}

}  // namespace ot3::settings
