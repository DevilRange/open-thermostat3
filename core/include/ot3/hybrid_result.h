#pragma once

#include <cstdint>

#include "ot3/hybrid_math.h"

namespace ot3::hybrid {

/// Flow setpoint that means "no heat".
inline constexpr float kFlowOffC = 10.0F;

/// State of the governor, with the numbers of spec 04, 2.4.
enum class State : std::uint8_t {
    Idle = 0,
    Demand = 1,
    BurnHold = 2,
    OffLock = 3,
    PulseOn = 4,
    PulseOff = 5,
    Frost = 6,
    Defrost = 7,
};

/// What the governor decided.
struct Decision {
    float flow_c = kFlowOffC;  ///< `tset`. Only valid with `heat`: use flow_setpoint()
    bool heat = false;         ///< `ch`
    State state = State::Idle;
    float degree_minutes = 0.0F;    ///< `dm`
    float duty_percent = kNoValue;  ///< `dutyPct`, only while pulsing
    bool heating_limited = false;   ///< `heatLimited`: too warm outside
    bool coasting = false;
    bool condensing_guard = false;  ///< `condGuard`
};

/// The flow setpoint for the caller. `flow_c` alone is not enough: without heat it can be NaN (spec 04, 4.10).
[[nodiscard]] constexpr float flow_setpoint(const Decision& decision) {
    return decision.heat ? decision.flow_c : kFlowOffC;
}

/// Result of one call (spec 04, 2.4).
struct Result {
    Decision decision;
    float curve_c = kNoValue;         ///< `tsetFF`
    float trim_k = 0.0F;              ///< `trim`
    float outside_now_c = kNoValue;   ///< `outEff`
    float outside_mean_c = kNoValue;  ///< `outAtt`
    bool on_fallback = false;         ///< `ffAbsent`: works without an outside temperature
    bool window_open = false;         ///< `openWindow`
    bool reach_assist = false;        ///< `reachAssist`
};

}  // namespace ot3::hybrid
