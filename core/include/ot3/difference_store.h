#pragma once

#include <cstdint>

#include "ot3/sensor_difference.h"
#include "ot3/storage.h"

/// Keeps the learned difference of the room sensors over a restart (F01, 5), in an entry of its own beside our
/// settings (StoragePair::ours).
namespace ot3::control {

/// Once at the start, before the first settings pass. An entry that is missing or damaged is the same as none.
void restore_difference(SensorDifference& difference, Storage& storage);

/// To be called in every pass; it writes at most once a day. False if that failed: the next try is a day later.
[[nodiscard]] bool store_difference(SensorDifference& difference, Storage& storage, std::uint32_t now_ms);

}  // namespace ot3::control
