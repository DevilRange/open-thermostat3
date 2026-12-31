#include "flow_bounds.h"

#include <algorithm>
#include <cmath>

#include "expectation.h"

namespace ot3::sim {

namespace {

constexpr double kAnyFlowC = 100.0;
constexpr double kRounding = 0.02;  // kelvin
/// The passes of the control are not exactly one second apart.
constexpr double kFewerPasses = 0.96;
constexpr double kMorePasses = 1.04;

/// After the limits of spec 01, 4.8. The lower one counts only when the limits are known for certain.
FlowBounds within_limits(const Truth& truth, double lowest_c, double highest_c) {
    const double lowest_setting_c = static_cast<double>(truth.settings.ch_min_c);
    const bool is_lifted = lowest_setting_c >= kIdleFlowC + kRounding;
    FlowBounds bounds{.may_rest = !is_lifted && lowest_c <= kIdleFlowC + kRounding,
                      .may_heat = is_lifted || highest_c > kIdleFlowC - kRounding};
    bounds.lowest_c = limits_are_settled(truth) ? limited_flow(lowest_c, truth) : kIdleFlowC;
    bounds.highest_c = std::min(std::max(highest_c, lowest_setting_c), truth.highest_flow_lately_c);
    return bounds;
}

}  // namespace

double pid_floor(const Truth& truth, double highest_flow_c) {
    constexpr double kLeastRangeK = 5.0;
    return std::max(kIdleFlowC,
                    std::min(static_cast<double>(truth.settings.pid_floor_c), highest_flow_c - kLeastRangeK));
}

std::int64_t slow_rounds_ms(const Truth& truth, int rounds) {
    // Each slow ID comes once in 26 rounds of five words (spec 02, 4.8). A word goes out 500 ms after the answer to the
    // one before (4.5).
    constexpr int kWordsPerRound = 26 * 5;
    constexpr std::int64_t kPauseMs = 500;
    constexpr double kSlowestAnswer = 1.2;  // of the usual time
    constexpr double kNoisyLine = 1.6;      // one word in six is sent again, after up to 1.5 s
    const double answer_ms = (*truth.knobs)[Knob::AnswerMs] * kSlowestAnswer;
    const auto word_ms = static_cast<double>(kPauseMs + 2 * truth.tick_ms) + answer_ms;
    const double noise = truth.knobs->is_on(Knob::Line) ? kNoisyLine : 1.0;
    return std::llround(static_cast<double>(rounds * kWordsPerRound) * word_ms * noise);
}

bool limits_are_settled(const Truth& truth) {
    // ID 57 is written and read in turns (spec 02, 4.6). After the user has raised CH max, the thermostat first reads
    // its own old limit back and lowers the flow to it, as the original does.
    const std::int64_t settled_ms = slow_rounds_ms(truth, 2) + 30 * kSecondMs;
    return std::min({truth.limits_age_ms, truth.link_good_ms, truth.running_ms}) > settled_ms;
}

/// The integral from before the start is taken over 10 s after it, but only while the network is there. So it can come
/// hours later, over the integral that has been running since (spec 01, 4.12).
double hybrid_curve_flow(double target_c, double design_flow_c, double outside_c) {
    constexpr double kDesignOutsideC = -10.0;
    constexpr double kSmallestLiftK = 5.0;
    constexpr double kEmitterExponent = 1.25;
    constexpr double kLargestLoad = 1.2;
    const double design_c = std::max(design_flow_c, target_c + kSmallestLiftK);
    const double load = (target_c - outside_c) / std::max(target_c - kDesignOutsideC, 1.0);
    return target_c + (design_c - target_c) * std::pow(std::clamp(load, 0.0, kLargestLoad), 1.0 / kEmitterExponent);
}

double hybrid_trim_gain(double lift_k) {
    constexpr double kGainPerK = 2.5 / 20.0;
    constexpr double kHighestGain = 6.0;
    return std::clamp(lift_k * kGainPerK, 1.0, kHighestGain);
}

bool BoundsModel::may_be_restored(const Truth& truth) {
    constexpr std::int64_t kTakenOverMs = 12 * kSecondMs;
    if (truth.running_ms <= truth.tick_ms) {
        connected_ms_ = -1;
    }
    if (truth.input->network && connected_ms_ < 0) {
        connected_ms_ = truth.now_ms;
    }
    return connected_ms_ >= 0 && truth.now_ms - connected_ms_ < kTakenOverMs;
}

void BoundsModel::remember_outside(const Truth& truth) {
    constexpr std::int64_t kFilterMs = 10 * kHourMs;  // five time constants of 2 h (spec 04, 2.2: outFilterH)
    if (truth.running_ms <= 0) {
        outside_.clear();
    } else if (truth.outside.has_value) {
        outside_.add(truth.now_ms, truth.outside.value_c);
        outside_.forget_before(truth.now_ms - kFilterMs);
    }
}

std::optional<FlowBounds> BoundsModel::update(const Truth& truth) {
    constexpr std::int64_t kLinkMs = 5 * kSecondMs;
    constexpr std::int64_t kSensorMs = 30 * kSecondMs;
    const SourceTruth& room = truth.room;
    const bool room_decides = truth.settings.mode == HeatingMode::Heat && truth.running_ms > kSensorMs &&
                              truth.link_good_ms > kLinkMs && !room.pending && truth.room_lately &&
                              room.good_ms > 2 * room.period_ms + kSensorMs;
    remember_outside(truth);
    const bool restored = may_be_restored(truth);
    if (!room_decides || restored || truth.settings.algorithm != Algorithm::Pid) {
        integral_.reset();
    }
    if (!room_decides || truth.settings.algorithm != Algorithm::Hybrid) {
        lowest_trim_k_ = -kMostTrimK;
    }
    if (!room_decides) {
        return std::nullopt;
    }
    const double target_c = static_cast<double>(truth.settings.room_setpoint_c);
    const Span error_k{.lowest = target_c - truth.room_lately->highest_c - kRounding,
                       .highest = target_c - truth.room_lately->lowest_c + kRounding};
    switch (truth.settings.algorithm) {
        case Algorithm::Pid:
            return pid(truth, error_k);
        case Algorithm::ConstantFlow: {
            const double offset_c = static_cast<double>(truth.settings.curve_offset_c);
            return band(truth, error_k, {.lowest = offset_c, .highest = offset_c});
        }
        case Algorithm::Curve:
            return curve(truth, error_k);
        case Algorithm::Hybrid:
            return hybrid(truth, error_k);
    }
    return std::nullopt;
}

FlowBounds BoundsModel::pid(const Truth& truth, const Span& error_k) {
    // The floor is the lower bound of the integral, and an output at the floor means "no heating" (F10).
    const Span floor{.lowest = limits_are_settled(truth) ? pid_floor(truth, truth.highest_flow_c) : kIdleFlowC,
                     .highest = pid_floor(truth, truth.highest_flow_lately_c)};
    const Span widest{.lowest = floor.lowest, .highest = truth.highest_flow_lately_c};
    Span integral = integral_.value_or(widest);
    const double per_pass =
        static_cast<double>(truth.settings.ki) * static_cast<double>(truth.tick_ms) / static_cast<double>(kSecondMs);
    integral.lowest += per_pass * error_k.lowest * (error_k.lowest > 0.0 ? kFewerPasses : kMorePasses);
    integral.highest += per_pass * error_k.highest * (error_k.highest > 0.0 ? kMorePasses : kFewerPasses);
    integral.lowest =
        limits_are_settled(truth) ? std::clamp(integral.lowest, widest.lowest, truth.highest_flow_c) : kIdleFlowC;
    // CH max has been removed: the floor rises at some moment before the limits are settled, and lifts the integral.
    integral.highest = std::clamp(integral.highest, floor.highest, widest.highest);
    integral_ = integral;
    const double gain = static_cast<double>(truth.settings.kp);
    const double lowest_c = integral.lowest + gain * error_k.lowest;
    const double highest_c = integral.highest + gain * error_k.highest;
    FlowBounds bounds = within_limits(truth, lowest_c, highest_c);
    bounds.may_rest = lowest_c <= floor.highest + kRounding;
    bounds.may_heat = highest_c > floor.lowest - kRounding;
    return bounds;
}

FlowBounds BoundsModel::band(const Truth& truth, const Span& error_k, const Span& wanted_c) {
    const auto [narrow_k, wide_k] = std::minmax(
        {static_cast<double>(truth.settings.band_bottom_k), static_cast<double>(truth.settings.band_top_k)});
    FlowBounds bounds = within_limits(truth, wanted_c.lowest, wanted_c.highest);
    const bool clearly_cold = error_k.lowest + narrow_k > 0.0;
    const bool clearly_warm = error_k.highest + wide_k < 0.0;
    bounds.may_rest = bounds.may_rest || !clearly_cold;
    bounds.may_heat = bounds.may_heat && !clearly_warm;
    return bounds;
}

/// Without a good value the curve goes on with the last one that came, also with that of an earlier source, for 4 h
/// after the time limit; then with the substitute of 0 degrees (spec 01, 8.4, and design decision 65).
double warmest_without_outside(const Truth& truth) {
    constexpr std::int64_t kReserveMs = kMinuteMs;
    const bool is_in_use =
        truth.outside_lately && truth.outside.silent_ms <= truth.outside.limit_ms + kCurveHoldMs + kReserveMs;
    return is_in_use ? std::max(truth.outside_lately->highest_c, kCurveSubstituteC) : kCurveSubstituteC;
}

FlowBounds BoundsModel::curve(const Truth& truth, const Span& error_k) {
    const SourceTruth& outside = truth.outside;
    if (outside.good_ms > 2 * outside.period_ms && truth.outside_lately) {
        const auto [low_c, high_c] = std::minmax({curve_flow(truth.settings, truth.outside_lately->lowest_c),
                                                  curve_flow(truth.settings, truth.outside_lately->highest_c)});
        return band(truth, error_k, {.lowest = low_c - kRounding, .highest = high_c + kRounding});
    }
    // An old value, or the substitute. Without a value that the curve can go on with it may be off.
    const bool gives_up = waits_for_boiler_outside(truth) || !truth.outside_known;
    const bool is_late = outside.silent_ms > outside.limit_ms + kMinuteMs;
    const double at_least_c = (is_late && !waits_for_boiler_outside(truth)) || !gives_up
                                  ? curve_flow(truth.settings, warmest_without_outside(truth)) - kRounding
                                  : kIdleFlowC;
    FlowBounds bounds = band(truth, error_k, {.lowest = at_least_c, .highest = kAnyFlowC});
    // No value is not a low request: CH min does not lift it (spec 01, 8.4, and design decision 40).
    bounds.may_rest = bounds.may_rest || gives_up;
    return bounds;
}

/// The integral of the trim grows only up to 1.5 K below the target, not while tap water is heated and not in the 30
/// minutes after a new target, which sets it anew (spec 04, 4.4 step 4, 4.6, 4.7 step 2).
void BoundsModel::follow_trim(const Truth& truth, const Span& error_k, double gain) {
    constexpr double kGrowsBelowK = 1.5;
    constexpr double kTimeS = 6000.0;
    constexpr double kFasterBelowZero = 2.5;
    constexpr double kNotAlways =
        0.5;  // it also stands still while the governor waits after a short burn (4.10, step 12)
    constexpr std::int64_t kAfterChangeMs = 30 * kMinuteMs;
    if (error_k.lowest <= 0.0 || truth.settings_age_ms <= kAfterChangeMs || truth.outside.good_ms == 0) {
        lowest_trim_k_ = -kMostTrimK;
        return;
    }
    if (error_k.highest <= kGrowsBelowK && !truth.hot_water) {
        const double speed = gain / kTimeS * (lowest_trim_k_ < 0.0 ? kFasterBelowZero : 1.0) * kNotAlways;
        const double seconds = static_cast<double>(truth.tick_ms) / static_cast<double>(kSecondMs);
        lowest_trim_k_ = std::min(lowest_trim_k_ + speed * error_k.lowest * seconds, kMostTrimK);
    }
}

/// In a room that is too cold (spec 04, 4.3 and 4.4). The curve learns 1 K a night at most.
double BoundsModel::lowest_hybrid_demand(const Truth& truth, const Span& error_k) {
    constexpr double kDesignFlowC = 55.0;
    constexpr double kLowestDesignC = 35.0;
    const double target_c = static_cast<double>(truth.settings.room_setpoint_c);
    const double nights = 1.0 + static_cast<double>(truth.now_ms / kDayMs);
    const double curve_c =
        hybrid_curve_flow(target_c, std::max(kDesignFlowC - nights, kLowestDesignC), outside_.highest());
    const double gain = hybrid_trim_gain(curve_c - target_c);
    follow_trim(truth, error_k, gain);
    return curve_c + std::clamp(error_k.lowest * gain + lowest_trim_k_, -kMostTrimK, kMostTrimK);
}

/// Of the time, while Hybrid pulses at low load (spec 04, 4.11): b = 3 minutes with a pause of 2T = 20 minutes, or the
/// load. The steady water is highest when it stands at the highest setpoint, plus what boilers allow above it.
double lowest_pulse_share(const Truth& truth, double demand_c) {
    constexpr double kEmitterBaseC = 27.0;
    constexpr double kAboveSetpointK = 5.0;
    constexpr double kShortest = 3.0 / 23.0;
    const double steady_c = truth.highest_flow_lately_c + kAboveSetpointK;
    const double load = (std::min(demand_c, truth.highest_flow_c) - kEmitterBaseC) / (steady_c - kEmitterBaseC);
    return std::clamp(load, kShortest, 1.0);
}

FlowBounds BoundsModel::hybrid(const Truth& truth, const Span& error_k) {
    // Up to 1 K below the target the heating limit may hold heating back (spec 04, 4.10, step 5), and on a mild day
    // the demand is too close to the target (step 6).
    constexpr double kLimitDoesNotActK = 1.2;
    constexpr double kNotMildK = 10.0;
    constexpr double kClearlyWarmK = 0.6;
    constexpr double kUsefulK = 2.0;  // water that is hardly warmer than the room does not heat it
    constexpr double kGuardC = 45.0;  // the condensing guard may hold the water back while the return is warm (4.12)
    // In a room that is this much too cold the correction by the room raises the demand (4.4, 4.7): no low load.
    constexpr double kFarTooColdK = 2.0;
    constexpr double kShareFarTooCold = 0.55;
    const double target_c = static_cast<double>(truth.settings.room_setpoint_c);
    // Without an outside value the room alone decides (4.7, step 4).
    const bool not_mild = outside_.empty() || outside_.highest() < target_c - kNotMildK;
    const bool must_heat = error_k.lowest > kLimitDoesNotActK && not_mild;
    const double demand_c = outside_.empty() ? kIdleFlowC : lowest_hybrid_demand(truth, error_k);
    const double useful_c = std::max(truth.room_lately->highest_c + kUsefulK, std::min(demand_c, kGuardC));
    const double share = lowest_pulse_share(truth, demand_c);
    return {.may_rest = !must_heat,
            .may_heat = error_k.highest > -kClearlyWarmK,
            .lowest_c = must_heat ? std::min(useful_c, truth.highest_flow_c) : kIdleFlowC,
            .highest_c = truth.highest_flow_lately_c,
            .least_share = error_k.lowest > kFarTooColdK ? std::max(share, kShareFarTooCold) : share,
            .lowest_demand_c = demand_c};
}

}  // namespace ot3::sim
