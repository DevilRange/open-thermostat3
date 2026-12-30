#pragma once

#include "ot3/control_settings.h"
#include "ot3/deviations.h"

namespace ot3::control {

/// What the heating mode and the state of the room sensor ask of the control pass (spec 01, 4.1). The defaults hold
/// until the first settings pass.
struct ModeDecision {
    bool ch_enable = true;
    bool manual = false;  ///< `manual_setpoint_c` decides, not an algorithm
    float manual_setpoint_c = kIdleFlowC;
    bool cooling = false;
};

[[nodiscard]] ModeDecision decide_mode(const ModeDecision& previous, const HeatingSettings& settings,
                                       bool sensor_failed, const Deviations& deviations);

}  // namespace ot3::control
