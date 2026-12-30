#include "ot3/request_rules.h"

namespace ot3::control {

namespace {

bool compensates_outside(const RequestInputs& inputs) {
    if (inputs.mode.manual) {
        return false;
    }
    return inputs.algorithm == Algorithm::Curve ||
           (inputs.algorithm == Algorithm::Hybrid && inputs.hybrid_uses_outside);
}

bool is_summer(const RequestInputs& inputs) {
    if (inputs.hybrid_call) {
        return false;
    }
    return !inputs.mode.ch_enable ||
           (inputs.algorithm == Algorithm::Hybrid && !inputs.mode.manual && inputs.hybrid_heating_limited);
}

}  // namespace

Requests decide_requests(const RequestInputs& inputs) {
    const bool heating_allowed = inputs.mode.ch_enable || inputs.hybrid_call;
    return {
        .heating = heating_allowed && inputs.flow_c > kIdleFlowC,
        .hot_water = inputs.hot_water_enabled,
        .cooling = inputs.mode.cooling && inputs.cooling_called,
        .outside_compensation = compensates_outside(inputs),
        .summer = is_summer(inputs),
    };
}

}  // namespace ot3::control
