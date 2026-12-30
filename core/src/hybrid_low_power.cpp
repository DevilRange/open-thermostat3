#include "ot3/hybrid_low_power.h"

#include <algorithm>
#include <cmath>

#include "ot3/elapsed.h"
#include "ot3/hybrid_result.h"
#include "ot3/hybrid_units.h"

namespace ot3::hybrid {

void LowPower::hold(ModulationLimit& limit) {
    if (!held_) {
        saved_ = limit;
        held_ = true;
    }
    limit = {0, true};
}

void LowPower::release(ModulationLimit& limit) {
    if (held_) {
        limit = saved_;
        held_ = false;
    }
}

void LowPower::change_limit(const ModulationLimit& wanted, ModulationLimit& limit) {
    if (held_ && new_limit_waits_) {
        saved_ = wanted;
    } else {
        limit = wanted;
    }
}

float LowPower::calibration_flow_c(const Settings& settings) const {
    constexpr float kFlowC = 65.0F;  // spec 04b, 4.4
    return below_cap(kFlowC, settings);
}

float LowPower::below_cap(float flow_c, const Settings& settings) const {
    if (!respects_cap_ || !(settings.emitter_cap_c > 0.0F)) {
        return flow_c;
    }
    // A cap below "no heating" means no heating, never a setpoint below it.
    return std::max(std::min(flow_c, settings.emitter_cap_c), kFlowOffC);
}

bool LowPower::hold_while_pulsing(bool wanted, ModulationLimit& limit) {
    if (calibrating_) {
        return false;
    }
    if (wanted) {
        hold(limit);
    } else {
        release(limit);
    }
    return held_;
}

bool LowPower::start_calibration(const CalibrationInput& input, bool limit_ignored, ModulationLimit& limit) {
    if (calibrating_ || limit_ignored || input.link_lost) {
        return false;
    }
    release(limit);
    hold(limit);
    calibrating_ = true;
    start_ms_ = input.now_ms;
    reference_c_ = input.flow_c;
    stable_since_.clear();
    return true;
}

void LowPower::cancel_calibration(ModulationLimit& limit) {
    if (calibrating_) {
        calibrating_ = false;
        release(limit);
    }
}

CalibrationStep LowPower::step_calibration(const CalibrationInput& input, ModulationLimit& limit) {
    if (!calibrating_) {
        return CalibrationStep::NotRunning;
    }
    const CalibrationStep step = measure(input);
    if (step != CalibrationStep::Running) {
        cancel_calibration(limit);
    }
    return step;
}

bool LowPower::burns(const CalibrationInput& input) const {
    return input.flame && (!needs_heating_flame_ || (input.ch_active && !input.hot_water_active));
}

bool LowPower::runs_high(const CalibrationInput& input) const {
    constexpr float kHighModulation = 70.0F;  // spec 04b, 4.4
    const bool is_possible = input.modulation_percent <= kPercent || !impossible_modulation_is_unknown_;
    return is_possible && input.modulation_percent > kHighModulation;
}

CalibrationStep LowPower::measure(const CalibrationInput& input) {
    constexpr std::uint32_t kLongestMs = 1'200'000;  // spec 04b, 4.4, also all below
    constexpr std::uint32_t kLimitWorksAfterMs = 180'000;
    constexpr std::uint32_t kHighForMs = 60'000;
    constexpr std::uint32_t kSettleMs = 240'000;
    constexpr float kStableK = 0.3F;
    constexpr std::uint32_t kStableForMs = 180'000;
    constexpr float kLowestPlausibleC = 30.0F;
    constexpr float kHighestPlausibleC = 90.0F;

    const std::uint32_t elapsed = elapsed_ms(input.now_ms, start_ms_);
    if (elapsed > kLongestMs || input.link_lost) {
        return CalibrationStep::Finished;
    }
    const bool burning = burns(input);
    if (!burning || elapsed <= kLimitWorksAfterMs || !runs_high(input)) {
        high_since_.clear();
    } else if (!high_since_.is_set()) {
        high_since_.set(input.now_ms);
    } else if (high_since_.elapsed_ms(input.now_ms) > kHighForMs) {
        return CalibrationStep::LimitIgnored;
    }
    if (!burning || elapsed <= kSettleMs) {
        return CalibrationStep::Running;
    }
    if (!(std::fabs(input.flow_c - reference_c_) < kStableK)) {
        stable_since_.clear();
        reference_c_ = input.flow_c;
    } else if (!stable_since_.is_set()) {
        stable_since_.set(input.now_ms);
    } else if (stable_since_.elapsed_ms(input.now_ms) > kStableForMs) {
        if (input.flow_c <= kLowestPlausibleC || kHighestPlausibleC <= input.flow_c) {
            return CalibrationStep::Finished;
        }
        lowest_flow_c_ = input.flow_c;
        return CalibrationStep::Found;
    }
    return CalibrationStep::Running;
}

}  // namespace ot3::hybrid
