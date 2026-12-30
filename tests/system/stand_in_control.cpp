// The control pass of the stand-in.
#include <algorithm>
#include <cmath>
#include <limits>

#include "expectation.h"
#include "ot3/elapsed.h"
#include "stand_in.h"

namespace ot3::sim {

namespace {

constexpr float kIdleC = 10.0F;
constexpr std::uint32_t kLockMs = 300'000;
constexpr float kFrostC = 6.0F;
constexpr float kFrostFlowC = 35.0F;
constexpr float kNoLimitC = 100.0F;
constexpr float kIntegralDeepC = -5000.0F;
constexpr float kSideEffect = 0.98F;
constexpr float kTraceK = 5.0F;
constexpr float kLeastRangeK = 5.0F;  // of the PID, above its floor
/// "Off" is a decision, not a number: a request of 10 or less is lifted to CH min (design decision 40).
constexpr float kOff = std::numeric_limits<float>::quiet_NaN();

}  // namespace

float StandIn::lowest_flow(const UserSettings& settings) {
    return std::max(kIdleC, settings.ch_min_c);
}

float StandIn::highest_flow(const UserSettings& settings) const {
    const float user_c =
        settings.ch_max_c > kIdleC && !has(Mistake::SetpointAboveMaximum) ? std::floor(settings.ch_max_c) : kNoLimitC;
    return std::min(user_c > kIdleC ? user_c : kNoLimitC, link_.boiler_limit_c());
}

float StandIn::limited(float wanted_c, const UserSettings& settings) const {
    if (std::isnan(wanted_c)) {
        return has(Mistake::SetpointNotANumber) ? wanted_c : kIdleC;
    }
    return std::min(std::max(wanted_c, lowest_flow(settings)), highest_flow(settings));
}

void StandIn::control(const StepInput& input) {
    if (memory_.last_room_c) {
        auto factor = static_cast<float>(room_filter_factor(input.settings));
        const bool side_effect = options_.fix_has_side_effect && options_.pushed_values_last_16_minutes;
        factor *= side_effect ? kSideEffect : 1.0F;
        const float before_c = memory_.filtered_c.value_or(*memory_.last_room_c);
        memory_.filtered_c = before_c + factor * (*memory_.last_room_c - before_c);
    }
    memory_.flow_c = limited(wanted_flow(input) + (trace_ ? kTraceK : 0.0F), input.settings);
    memory_.heating = memory_.flow_c > kIdleC || std::isnan(memory_.flow_c) || has(Mistake::HeatingWithoutSetpoint);
    saved_integral_c_ = memory_.integral_c;
}

float StandIn::wanted_flow(const StepInput& input) {
    const UserSettings& settings = input.settings;
    if (link_.lost()) {
        return kOff;
    }
    end_lock(input.now_ms);
    if (settings.mode == HeatingMode::Manual) {
        return has(Mistake::ManualNeedsRoom) && !memory_.last_room_c ? kOff : settings.manual_setpoint_c;
    }
    if (settings.mode != HeatingMode::Heat) {
        const bool heats = has(Mistake::HeatsWhenOff) && memory_.room_failed && settings.heat_on_sensor_failure;
        const bool frost = settings.mode == HeatingMode::Off && settings.algorithm == Algorithm::Hybrid &&
                           !memory_.room_failed && memory_.filtered_c.value_or(kNoLimitC) < kFrostC;
        return frost ? kFrostFlowC : (heats ? settings.sensor_failure_setpoint_c : kOff);
    }
    if (memory_.room_failed) {
        return settings.heat_on_sensor_failure ? settings.sensor_failure_setpoint_c : kOff;
    }
    return memory_.filtered_c ? algorithm_flow(input) : kOff;
}

float StandIn::algorithm_flow(const StepInput& input) {
    switch (input.settings.algorithm) {
        case Algorithm::Pid:
            return pid_flow(input.settings);
        case Algorithm::ConstantFlow:
            return band_flow(input, 0.0F);
        case Algorithm::Curve:
            return band_flow(input, curve_outside(input));
        case Algorithm::Hybrid: {  // here: the curve with a pause after each time of heating
            const bool heated = memory_.band_heats && !memory_.locked_since_ms;
            const float flow_c = band_flow(input, memory_.last_outside_c.value_or(0.0F));
            if (heated && !memory_.band_heats) {
                memory_.locked_since_ms = input.now_ms;
            }
            return memory_.locked_since_ms ? kOff : flow_c;
        }
    }
    return kOff;
}

void StandIn::end_lock(std::uint32_t now_ms) {
    const bool over = memory_.locked_since_ms && has_elapsed(now_ms, *memory_.locked_since_ms, kLockMs);
    if (over && !has(Mistake::LockoutNeverEnds)) {
        memory_.locked_since_ms.reset();
    }
}

/// Of PID and band. The fault makes a request of it, which is lifted to CH min, as K05.
float StandIn::off() const {
    return has(Mistake::WarmRoomIgnored) ? kIdleC : kOff;
}

float StandIn::pid_flow(const UserSettings& settings) {
    const float highest_c = highest_flow(settings);
    const float floor_c = std::max(kIdleC, std::min(settings.pid_floor_c, highest_c - kLeastRangeK));
    const float lowest_c = has(Mistake::ColdRoomIgnored) ? kIntegralDeepC : floor_c;
    const float error_k = settings.room_setpoint_c - *memory_.filtered_c;
    memory_.integral_c = std::clamp(memory_.integral_c + settings.ki * error_k, lowest_c, highest_c);
    const float wanted_c = memory_.integral_c + settings.kp * error_k;
    if (wanted_c > lowest_c) {
        return wanted_c;
    }
    return off();
}

float StandIn::band_flow(const StepInput& input, std::optional<float> outside_c) {
    const UserSettings& settings = input.settings;
    if (!outside_c) {
        memory_.band_heats = false;
        return kOff;
    }
    const float edge_k = memory_.band_heats ? settings.band_top_k : settings.band_bottom_k;
    memory_.band_heats = memory_.filtered_c.value_or(kNoLimitC) < settings.room_setpoint_c + edge_k;
    return memory_.band_heats ? settings.curve_offset_c + settings.curve_slope * *outside_c : off();
}

}  // namespace ot3::sim
