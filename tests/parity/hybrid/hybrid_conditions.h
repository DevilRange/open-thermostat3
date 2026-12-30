#pragma once

#include <cmath>
#include <cstdint>

#include "hybrid_world.h"

namespace ot3::test {

/// What the user did just before a control pass.
struct Actions {
    bool reset = false;
    bool curve_edited = false;
    bool limit_changed = false;
};

/// The conditions of decision 0006: when a fix may change something. They look at the run with the
/// original's behaviour only. Each one stays true once it has been.
class FixConditions {
public:
    bool hot_water = false;
    bool pause_is_long = false;
    bool burn_hold_without_flame = false;
    bool integral_moved_without_request = false;
    bool target_rose = false;
    bool fallback_was_held = false;
    bool window_open = false;
    bool sensor_changed = false;
    bool ended_for_weeks = false;
    bool a_day_has_passed = false;
    bool burn_was_interrupted = false;
    bool assist_ran = false;
    bool was_reset = false;
    bool curve_was_edited = false;
    bool limit_changed_while_held = false;
    bool calibration_saw_other_flame = false;
    bool impossible_modulation = false;
    bool low_power_above_cap = false;
    bool outside_was_lost = false;
    bool learned_value_was_changed = false;  ///< in the settings; no incident does that

    /// Before a pass, with the actions already done.
    void look_before(const World& world, const Actions& actions) {
        state_before_ = world.algorithm.result().decision.state;
        was_reset |= actions.reset;
        curve_was_edited |= actions.curve_edited;
        limit_changed_while_held |= actions.limit_changed && was_held_;
    }

    void look_after(const World& world) {
        using hybrid::State;
        ++seconds_;
        a_day_has_passed |= seconds_ > 24 * 3600;
        was_held_ = world.low_power.calibrating() || (world.limit.max_percent == 0 && world.limit.always_sent);
        look_at_low_power(world);
        look_at_sensor(world);
        const hybrid::Inputs& in = world.inputs;
        const bool target_known = hybrid::known(in.target_c);
        if (world.other_algorithm || world.low_power.calibrating()) {
            return;
        }
        look_at_outside(in);
        const hybrid::Result& result = world.algorithm.result();
        const State state = result.decision.state;
        const float error = in.target_c - in.room_c;
        const bool burning = in.boiler.flame && in.boiler.ch_active && !in.boiler.hot_water_active;
        const bool idle_before = state_before_ == State::Idle || state_before_ == State::Frost;

        hot_water |= in.boiler.hot_water_active;
        burn_was_interrupted |= was_burning_ && in.boiler.hot_water_active;
        was_burning_ = burning;
        if (state != State::OffLock) {
            pause_start_ms_ = in.now_ms;
        }
        pause_is_long |= in.now_ms - pause_start_ms_ >= 3000U * world.settings.min_off_s;
        burn_hold_without_flame |= state == State::BurnHold && !burning;
        const bool falls_below_0 = error < 0.0F && world.algorithm.learned().trim_integral_k < 0.0F;
        const bool is_held_back = result.window_open || result.decision.heating_limited;
        look_for_setback(in);
        integral_moved_without_request |=
            !in.heating_enabled || (idle_before && falls_below_0 && (after_setback_ || is_held_back || was_held_back_));
        was_held_back_ = is_held_back;
        window_open |= result.window_open;
        const bool pulses = state == State::PulseOn || state == State::PulseOff;
        const bool wants_assist = error >= 0.8F && result.trim_k >= world.settings.trim_limit_k - 0.2F;
        assist_ran |= result.reach_assist || (pulses && wants_assist);

        if (target_known) {
            const float change = in.target_c - last_target_c_;
            target_rose |= change > 1.0F;
            if (std::fabs(change) > 0.5F) {
                target_changed_ = true;
                target_change_ms_ = in.now_ms;
            }
            last_target_c_ = in.target_c;
        }
        const bool held = in.boiler.hot_water_active || state_before_ == State::OffLock ||
                          state_before_ == State::Defrost ||
                          (target_changed_ && in.now_ms - target_change_ms_ <= 1'800'000);
        fallback_was_held |= result.on_fallback && held;
    }

private:
    void look_at_low_power(const World& world) {
        const hybrid::CalibrationInput& in = world.calibration;
        const float cap = world.settings.emitter_cap_c;
        const bool calibrates = world.low_power.calibrating() || was_calibrating_;
        was_calibrating_ = world.low_power.calibrating();
        calibration_saw_other_flame |= calibrates && in.flame && (!in.ch_active || in.hot_water_active);
        impossible_modulation |= calibrates && in.flame && in.modulation_percent > 100.0F;
        low_power_above_cap |= was_held_ && cap > 0.0F && cap < 80.0F;
    }

    /// After a lower target, or a start, until the room is as cold as wanted.
    void look_for_setback(const hybrid::Inputs& in) {
        after_setback_ = after_setback_ && !(in.target_c - in.room_c >= 0.0F);
        if (std::fabs(in.target_c - last_target_c_) > 0.5F) {
            after_setback_ = in.target_c < last_target_c_;
        }
    }

    /// Hybrid has had no value for more than 4 hours, or has one again after that.
    void look_at_outside(const hybrid::Inputs& in) {
        constexpr std::uint32_t kHoldMs = 14'400'000;
        outside_was_lost |= outside_seen_ && in.now_ms - outside_ms_ > kHoldMs;
        if (hybrid::known(in.outside_c)) {
            outside_seen_ = true;
            outside_ms_ = in.now_ms;
        }
    }

    void look_at_sensor(const World& world) {
        sensor_changed |= world.inputs.room_sensor != sensor_;
        sensor_ = world.inputs.room_sensor;
    }

    long seconds_ = 0;
    hybrid::State state_before_ = hybrid::State::Idle;
    bool was_held_ = false;
    bool was_calibrating_ = false;
    bool was_burning_ = false;
    bool was_held_back_ = false;
    bool after_setback_ = true;
    std::uint32_t pause_start_ms_ = 0;
    float last_target_c_ = hybrid::kNoValue;
    bool target_changed_ = false;
    std::uint32_t target_change_ms_ = 0;
    hybrid::RoomSensorNumber sensor_ = kNoInputs.room_sensor;
    bool outside_seen_ = false;
    std::uint32_t outside_ms_ = 0;
};

}  // namespace ot3::test
