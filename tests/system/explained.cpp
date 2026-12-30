#include "explained.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "flow_bounds.h"

namespace ot3::sim {

namespace {

constexpr double kAtLimitK = 0.1;

double target_of(const Truth& truth) {
    return static_cast<double>(truth.settings.room_setpoint_c);
}

double room_error_k(const Truth& truth, const ThermostatState& state) {
    return target_of(truth) - static_cast<double>(state.room_c);
}

/// 0 to 1. NaN if the steady water is not known yet.
double low_load(const Truth& truth, const ThermostatState& state) {
    constexpr double kEmitterBaseC = 27.0;
    const double span_k = static_cast<double>(state.hybrid.steady_flow_c) - kEmitterBaseC;
    return std::clamp((hybrid_demand(truth, state) - kEmitterBaseC) / span_k, 0.0, 1.0);
}

/// The condensing guard comes last. While it pulses, it heats with the lowest flow that it knows, or with a little more
/// than the demand.
double hybrid_flow(const Truth& truth, const ThermostatState& state) {
    constexpr double kAboveDemandK = 2.0;
    const double demand_c = hybrid_demand(truth, state);
    const HybridMemory& memory = state.hybrid;
    const auto known_c =
        static_cast<double>(std::isfinite(memory.lowest_flow_c) ? memory.lowest_flow_c : memory.steady_flow_c);
    const bool pulses = state.hybrid_phase == HybridPhase::Pulses && std::isfinite(known_c);
    const double wanted_c = pulses ? std::max(demand_c + kAboveDemandK, known_c) : demand_c;
    return std::isnan(memory.guard_c) ? wanted_c : std::min(wanted_c, static_cast<double>(memory.guard_c));
}

FlowApart from_zero_to(double apart_k) {
    return {.lowest_k = std::min(apart_k, 0.0), .highest_k = std::max(apart_k, 0.0)};
}

double lifted_to(const Truth& truth) {
    return std::max(kIdleFlowC, static_cast<double>(truth.settings.ch_min_c));
}

/// How much higher the output of the PID is on the right side.
double pid_apart(const Truth& truth, const ThermostatState& left, const ThermostatState& right) {
    const double room_k = static_cast<double>(left.room_c) - static_cast<double>(right.room_c);
    return static_cast<double>(right.integral_c) - static_cast<double>(left.integral_c) +
           static_cast<double>(truth.settings.kp) * room_k;
}

}  // namespace

double hybrid_curve(const Truth& truth, const ThermostatState& state) {
    const HybridMemory& memory = state.hybrid;
    if (memory.on_fallback) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    const double design_c = static_cast<double>(memory.design_flow_c) + static_cast<double>(memory.assist_k);
    return hybrid_curve_flow(target_of(truth), std::min(design_c, kHighestDesignC),
                             static_cast<double>(memory.outside_short_c));
}

double hybrid_gain(const Truth& truth, const ThermostatState& state) {
    const double lift_k = hybrid_curve(truth, state) - target_of(truth);
    return std::isfinite(lift_k) ? hybrid_trim_gain(lift_k) : 0.0;
}

double hybrid_demand(const Truth& truth, const ThermostatState& state) {
    constexpr double kDeadbandK = 0.3;
    constexpr double kInDeadband = 0.1;
    constexpr double kMostTrimK = 8.0;
    const double curve_c = hybrid_curve(truth, state);
    const double error_k = room_error_k(truth, state);
    const double part = std::abs(error_k) <= kDeadbandK ? kInDeadband : 1.0;
    const double trim_k = error_k * hybrid_gain(truth, state) * part + static_cast<double>(state.hybrid.trim_k);
    return (std::isfinite(curve_c) ? curve_c : 0.0) + std::clamp(trim_k, -kMostTrimK, kMostTrimK);
}

double apart(float left, float right) {
    return std::abs(static_cast<double>(left) - static_cast<double>(right));
}

FlowApart explained_by_integral(const Truth& truth, const ThermostatState& left, const ThermostatState& right) {
    const double apart_k = pid_apart(truth, left, right);
    const auto [lower_c, higher_c] = std::minmax(left.flow_setpoint_c, right.flow_setpoint_c);
    const bool at_limit = static_cast<double>(lower_c) <= lifted_to(truth) + kAtLimitK ||
                          static_cast<double>(higher_c) >= truth.highest_flow_c - kAtLimitK ||
                          !limits_are_settled(truth);
    return at_limit ? from_zero_to(apart_k) : FlowApart{.lowest_k = apart_k, .highest_k = apart_k};
}

FlowApart explained_by_memory(const Truth& truth, const ThermostatState& left, const ThermostatState& right,
                              double water_k) {
    FlowApart apart = from_zero_to(hybrid_flow(truth, right) - hybrid_flow(truth, left));
    if (left.hybrid_phase == HybridPhase::Holds && right.hybrid_phase == HybridPhase::Holds) {
        apart.lowest_k = std::min(apart.lowest_k, water_k);
        apart.highest_k = std::max(apart.highest_k, water_k);
    }
    return apart;
}

bool floor_explains(const Truth& truth, const ThermostatState& left, const ThermostatState& right, double tolerance_k) {
    const double higher_k = left.heating ? -pid_apart(truth, left, right) : pid_apart(truth, left, right);
    const auto flow_c = static_cast<double>(left.heating ? left.flow_setpoint_c : right.flow_setpoint_c);
    const double floor_c = std::max(lifted_to(truth), static_cast<double>(truth.settings.pid_floor_c));
    return higher_k > 0.0 && flow_c <= floor_c + higher_k + tolerance_k;
}

bool limit_explains(const Truth& truth, const ThermostatState& left, const ThermostatState& right) {
    constexpr double kBelowTargetK = 3.0;
    constexpr double kHysteresisK = 1.0;
    constexpr double kEndsAtK = 1.0;  // colder than that and it heats although it is warm outside
    constexpr double kRoundingK = 0.05;
    const bool left_limited = left.hybrid_phase == HybridPhase::Limited;
    if (left_limited == (right.hybrid_phase == HybridPhase::Limited)) {
        return false;
    }
    const ThermostatState& limited = left_limited ? left : right;
    const ThermostatState& free = left_limited ? right : left;
    const double limit_c = target_of(truth) - kBelowTargetK;
    return target_of(truth) - static_cast<double>(limited.room_c) <= kEndsAtK + kRoundingK &&
           static_cast<double>(limited.hybrid.outside_long_c) >= limit_c - kHysteresisK - kRoundingK &&
           static_cast<double>(free.hybrid.outside_long_c) <= limit_c + kRoundingK;
}

double trim_speed(const Truth& truth, const ThermostatState& state) {
    constexpr double kIntegralTimeS = 6000.0;
    constexpr double kLargestErrorK = 1.5;
    constexpr double kUnwindsFaster = 2.5;
    const double error_k = room_error_k(truth, state);
    if (!(std::abs(error_k) <= kLargestErrorK)) {
        return 0.0;
    }
    const bool unwinds = error_k * static_cast<double>(state.hybrid.trim_k) < 0.0;
    return hybrid_gain(truth, state) / kIntegralTimeS * error_k * (unwinds ? kUnwindsFaster : 1.0);
}

void StageLag::update(const Truth& truth, const ThermostatState& original) {
    constexpr std::int64_t kStageMs = 10 * kSecondMs;
    if (!original.heating || truth.settings.algorithm != Algorithm::Hybrid) {
        *this = {};
        return;
    }
    const auto flow_c = static_cast<double>(original.flow_setpoint_c);
    if (!mark_c_ || truth.now_ms - mark_ms_ >= kStageMs) {
        before_c_ = mark_c_;
        mark_c_ = flow_c;
        mark_ms_ = truth.now_ms;
    }
    most_k_ = std::max(std::abs(flow_c - *mark_c_), std::abs(flow_c - before_c_.value_or(flow_c)));
}

void FallbackApart::update(const Truth& truth, const ThermostatState& left, const ThermostatState& right) {
    constexpr std::int64_t kLearnsMs = 30 * kMinuteMs;
    const bool alike = left.heating && right.heating && left.hybrid_phase == right.hybrid_phase;
    if (!left.hybrid.on_fallback || !right.hybrid.on_fallback) {
        *this = {};
    } else if (both_heat_ms_ < kLearnsMs && alike) {
        const double flow_k = static_cast<double>(right.flow_setpoint_c) - static_cast<double>(left.flow_setpoint_c);
        both_heat_ms_ += truth.tick_ms;
        apart_ = {.lowest_k = std::min(apart_.lowest_k, flow_k), .highest_k = std::max(apart_.highest_k, flow_k)};
    }
}

bool demand_explains(const Truth& truth, const ThermostatState& left, const ThermostatState& right) {
    constexpr double kAboveTargetK = 3.0;
    constexpr double kStartsAgainK = -0.1;
    constexpr double kNearTargetK = 0.3;
    constexpr double kRoundingK = 0.1;
    const bool left_rests = left.hybrid_phase == HybridPhase::Rests;
    if (left_rests == (right.hybrid_phase == HybridPhase::Rests)) {
        return false;
    }
    const ThermostatState& resting = left_rests ? left : right;
    const ThermostatState& active = left_rests ? right : left;
    const double error_k = room_error_k(truth, resting);
    if (std::isnan(hybrid_curve(truth, left)) || std::isnan(hybrid_curve(truth, right))) {
        return error_k <= kNearTargetK;
    }
    const double limit_c = target_of(truth) + kAboveTargetK;
    return error_k < kStartsAgainK || (hybrid_demand(truth, resting) <= limit_c + kRoundingK &&
                                       hybrid_demand(truth, active) >= limit_c - kRoundingK);
}

bool load_explains(const Truth& truth, const ThermostatState& left, const ThermostatState& right) {
    constexpr double kPulsesBelow = 0.85;
    constexpr double kBurnsOnAbove = 0.9;
    constexpr double kRounding = 0.02;
    const bool left_pulses = left.hybrid_phase == HybridPhase::Pulses;
    const ThermostatState& pulsing = left_pulses ? left : right;
    const ThermostatState& burning = left_pulses ? right : left;
    if (pulsing.hybrid_phase != HybridPhase::Pulses ||
        (burning.hybrid_phase != HybridPhase::Heats && burning.hybrid_phase != HybridPhase::Holds)) {
        return false;
    }
    const double load = low_load(truth, burning);
    return (std::isnan(load) || load >= kPulsesBelow - kRounding) &&
           low_load(truth, pulsing) <= kBurnsOnAbove + kRounding;
}

PulseTimes pulse_times(const Truth& truth, const ThermostatState& state) {
    constexpr double kShortestS = 180.0;  // of a burn and of a pause
    constexpr double kPeriodS = 600.0;
    constexpr double kSmallestLoad = 0.02;
    const double load = low_load(truth, state);
    if (!std::isfinite(load)) {
        return {};
    }
    const double smaller = std::min(load, 1.0 - load);
    if (smaller * kPeriodS >= kShortestS) {
        return {.on_s = kPeriodS * load, .off_s = kPeriodS * (1.0 - load)};
    }
    // The shorter phase would be too short: it gets the shortest time, and the other one becomes longer.
    const double other_s =
        std::clamp(kShortestS / std::max(smaller, kSmallestLoad) - kShortestS, kPeriodS - kShortestS, 2.0 * kPeriodS);
    return load < 0.5 ? PulseTimes{.on_s = kShortestS, .off_s = other_s}
                      : PulseTimes{.on_s = other_s, .off_s = kShortestS};
}

}  // namespace ot3::sim
