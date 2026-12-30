#pragma once

#include <cstddef>

#include "ot3/mqtt_topics.h"
#include "short_text.h"

namespace ot3::network {

/// The names of this unit in the network (spec 05a, 8.3). Phones, bookmarks and Home Assistant rely on them.
struct Names {
    static constexpr std::size_t kLongest = 32;
    static constexpr std::size_t kMacText = 17;

    ShortText<kLongest> host;      ///< `diyless-thermostat-a1b2c3`, also the name of the open network
    ShortText<kLongest> instance;  ///< `DIYless Thermostat a1b2c3`
    ShortText<kMacText> mac;       ///< `AA:BB:CC:A1:B2:C3`
};
[[nodiscard]] Names names_of(const mqtt::MacAddress& mac);

}  // namespace ot3::network
