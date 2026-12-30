#pragma once

#include "ot3/control_settings.h"
#include "ot3/mode_table.h"
#include "ot3/requests.h"

namespace ot3::control {

struct RequestInputs {
    ModeDecision mode;
    Algorithm algorithm = Algorithm::Pid;  ///< the one of the last control pass
    float flow_c = kIdleFlowC;
    bool hybrid_call = false;  ///< Hybrid asks for heat although heating is off
    bool hybrid_uses_outside = false;
    bool hybrid_heating_limited = false;
    bool cooling_called = false;
    bool hot_water_enabled = false;
};

/// The wishes of the control for ID 0 (spec 01, 4.9).
[[nodiscard]] Requests decide_requests(const RequestInputs& inputs);

}  // namespace ot3::control
