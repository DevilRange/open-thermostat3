#pragma once

#include <cstdint>

#include "ot3/hybrid_burn.h"
#include "ot3/hybrid_condensing.h"
#include "ot3/hybrid_defrost.h"
#include "ot3/hybrid_deviations.h"
#include "ot3/hybrid_pass.h"
#include "ot3/hybrid_pulse.h"
#include "ot3/hybrid_result.h"
#include "ot3/hybrid_settings.h"
#include "ot3/hybrid_time_mark.h"

namespace ot3::hybrid {

/// Decides when the burner may run and with which flow setpoint (spec 04, 4.9 to 4.12). A demand of NaN means "no
/// heat"; only frost protection works then.
class Governor {
public:
    explicit Governor(const HybridDeviations& deviations)
        : burns_(deviations),
          pause_has_a_maximum_(deviations.pause_has_a_maximum),
          burn_hold_needs_flame_(deviations.burn_hold_needs_flame) {}

    [[nodiscard]] Decision step(const Pass& pass, const Settings& settings, float demand_c, float outside_mean_c);

    /// Quick setback: no heat until the room has cooled down to the new target (spec 04, 4.6).
    void start_coasting() { coasting_ = true; }
    /// The trim has to stand still, `freeze`.
    [[nodiscard]] bool holds_trim() const { return holds_trim_; }

    /// The last call asked for no heat, or only against frost.
    [[nodiscard]] bool has_no_demand() const { return state_ == State::Idle || state_ == State::Frost; }

    void clear_ended_defrost(std::uint32_t now_ms) { defrost_.clear_if_ended(now_ms); }

    [[nodiscard]] const BurnTracker& burns() const { return burns_; }
    [[nodiscard]] BurnTracker& burns() { return burns_; }
    /// Hours with heat requested, `demandHours`.
    [[nodiscard]] float demand_hours() const { return demand_hours_; }
    void set_demand_hours(float hours) { demand_hours_ = hours; }

private:
    [[nodiscard]] bool frost_active(const Pass& pass, const Settings& settings);
    [[nodiscard]] Decision without_demand(State state, float flow_c) const;
    void update_degree_minutes(const Pass& pass, float demand_c);
    void update_heating_limit(const Pass& pass, const Settings& settings, float outside_mean_c);
    [[nodiscard]] bool too_warm_for_long(const Pass& pass);

    [[nodiscard]] Transition next_state(const Pass& pass, const Settings& settings, float demand_c);
    [[nodiscard]] State after_demand(const Pass& pass, const Settings& settings, float demand_c);
    [[nodiscard]] State after_off_lock(std::uint32_t now_ms, const Settings& settings) const;
    [[nodiscard]] Transition after_pulse(const Pass& pass, const Settings& settings, float demand_c);
    [[nodiscard]] float load(const Settings& settings, float demand_c) const;

    [[nodiscard]] float target_flow(const Pass& pass, float demand_c) const;
    [[nodiscard]] float below_condensing_guard(const Pass& pass, const Settings& settings, float demand_c,
                                               float flow_c);
    [[nodiscard]] bool needs_ramp(const Settings& settings) const;
    [[nodiscard]] float ramped(const Pass& pass, const Settings& settings, float flow_c) const;

    BurnTracker burns_;
    CondensingGuard condensing_;
    DefrostDetector defrost_;
    LowLoadPulse pulse_;

    bool pause_has_a_maximum_;
    bool burn_hold_needs_flame_;

    State state_ = State::Idle;
    bool coasting_ = false;
    bool heating_limited_ = false;
    bool holds_trim_ = false;
    float degree_minutes_ = 0.0F;
    float demand_hours_ = 0.0F;
    float last_flow_c_ = kNoValue;  ///< setpoint of the last call, NaN without heat, `lastTset`
    TimeMark off_lock_start_;
    TimeMark too_warm_since_;
};

}  // namespace ot3::hybrid
