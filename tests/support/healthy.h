#pragma once

#include "ot3/update/trial.h"

namespace ot3::test {

/// A new version that works, at its first pass.
inline constexpr update::Health kHealthy{
    .control_passes = 0,
    .is_storage_working = true,
    .has_stm32_answered = true,
    .has_network = true,
    .is_connected = true,
    .is_hotspot_up = false,
    .is_web_answering = true,
    .answering = {.boiler = true, .room = true},
    .missing = {.boiler = false, .room = false},
};

}  // namespace ot3::test
