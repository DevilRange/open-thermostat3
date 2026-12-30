#pragma once

#include "ot3/settings.h"
#include "ot3/storage.h"

/// What the original does at the start with the storage of its older versions (spec 03a, 4.1).
namespace ot3::settings {

/// Before CH min there was a "floor mode" with a temperature of its own. Runs before the settings are read.
void move_floor_mode(Storage& storage);

/// An installation that already uses MQTT keeps its topics, a new one gets topics with the device ID. Runs after the
/// settings were read, if there is no entry `mqttIdTopics`. One that cannot be read counts as there.
void choose_topics(Settings& settings, Storage& storage);

}  // namespace ot3::settings
