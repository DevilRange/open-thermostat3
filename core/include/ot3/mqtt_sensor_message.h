#pragma once

#include "ot3/mqtt_announcement.h"
#include "ot3/mqtt_discovery.h"
#include "ot3/mqtt_entities.h"

/// The announcement of a sensor or a binary sensor (spec 03d, 4.7, last table), up to the device.
namespace ot3::mqtt {

[[gnu::noinline]] void write_entity(Announcement& out, const Entity& entity, const Topics& topics,
                                    const AnnouncedFacts& facts);
[[gnu::noinline]] void write_outside_fallback(Announcement& out, const Topics& topics, const AnnouncedFacts& facts);

}  // namespace ot3::mqtt
