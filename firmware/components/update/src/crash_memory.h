#pragma once

#include "ot3/update/early_crashes.h"

namespace ot3::update {

/// Survives a restart, but not a power cut. For one task at a time.
[[nodiscard]] EarlyCrashes early_crashes();

}  // namespace ot3::update
