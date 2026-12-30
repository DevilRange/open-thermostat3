#pragma once

#include <string_view>

namespace ot3::network {

/// One line in the log of the unit: a warning, made of two parts.
void note_mqtt(std::string_view what, std::string_view detail = {});

/// The same about a topic. Of that only the part behind the last "/" is named: before it stands the number of the unit,
/// and people post their logs (decision 80).
inline void note_mqtt_topic(std::string_view what, std::string_view topic) {
    note_mqtt(what, topic.substr(topic.rfind('/') + 1));
}

}  // namespace ot3::network
