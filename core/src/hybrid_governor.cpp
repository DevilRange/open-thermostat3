#include "ot3/hybrid_governor.h"

#include <algorithm>
#include <cmath>

#include "ot3/hybrid_math.h"
#include "ot3/hybrid_units.h"

namespace ot3::hybrid {
namespace {

constexpr float kWarmEnoughK = -0.1F;  // spec 04, 4.10: at this error coasting ends and idle may become demand

/// States that ask for heat because of the demand.
bool heats(State state) {
    return state == State::Demand || state == State::BurnHold || state == State::PulseOn || state == State::Defrost;
}

/// The setpoint stays above the water temperature, so that the burner does not cut out (spec 04, 4.10, step 9).
float burn_hold_flow(const Pass& pass, float demand_c, bool burns_very_short) {
    constexpr float kMarginK = 2.0F;
    constexpr float kLargeMarginK = 5.0F;
    const float above_water = pass.in.boiler.flow_c + (burns_very_short ? kLargeMarginK : kMarginK);
    return demand_c < above_water ? above_water : demand_c;
}

float within_fixed_limits(const Pass& pass, const Settings& settings, float flow_c) {
    if (settings.boiler_floor_c > 0.0F && pass.ch_burning && flow_c < settings.boiler_floor_c) {
        flow_c = settings.boiler_floor_c;
    }
    if (settings.emitter_cap_c > 0.0F && settings.emitter_cap_c < flow_c) {
        flow_c = settings.emitter_cap_c;
    }
    return settings.ch_max_c < flow_c ? settings.ch_max_c : flow_c;
}

}  // namespace

Decision Governor::step(const Pass& pass, const Settings& settings, float demand_c, float outside_mean_c) {
    // Spec 04, 2.2 `frostFlow`. Whatever the cap of the emitters is (design decision 77).
    constexpr float kFrostFlowC = 35.0F;
    if (burns_.step(pass, demand_c, last_flow_c_)) {
        degree_minutes_ = 0.0F;
    }
    if (frost_active(pass, settings)) {
        holds_trim_ = true;
        last_flow_c_ = kFrostFlowC;
        return without_demand(State::Frost, last_flow_c_);
    }
    if (!pass.in.heating_enabled) {
        state_ = State::Idle;
        coasting_ = false;
        holds_trim_ = false;
        last_flow_c_ = kNoValue;
        return without_demand(State::Idle, kFlowOffC);
    }
    update_degree_minutes(pass, demand_c);
    update_heating_limit(pass, settings, outside_mean_c);
    coasting_ = coasting_ && pass.error_k < kWarmEnoughK;
    if (settings.appliance == Appliance::HeatPump) {
        defrost_.watch(pass.in.now_ms, pass.in.boiler.flow_c, state_ == State::Demand && pass.ch_burning);
    }

    const Transition transition = next_state(pass, settings, demand_c);
    state_ = transition.state;
    holds_trim_ = state_ == State::OffLock || state_ == State::Defrost;
    Decision decision = without_demand(state_, kFlowOffC);
    decision.duty_percent = transition.duty_percent;
    decision.heating_limited = heating_limited_;
    decision.coasting = coasting_;
    if (!heats(state_)) {
        last_flow_c_ = kNoValue;
        return decision;
    }
    const float wanted = target_flow(pass, demand_c);
    const float guarded = below_condensing_guard(pass, settings, demand_c, wanted);
    decision.condensing_guard = guarded < wanted;
    const float limited_flow = within_fixed_limits(pass, settings, guarded);
    demand_hours_ += pass.dt_s / kSecondsPerHour;
    decision.flow_c = needs_ramp(settings) ? ramped(pass, settings, limited_flow) : limited_flow;
    last_flow_c_ = decision.flow_c;
    decision.heat = decision.flow_c > kFlowOffC;
    return decision;
}

bool Governor::frost_active(const Pass& pass, const Settings& settings) {
    constexpr float kHysteresisK = 1.0F;  // spec 04, 4.10, step 2
    const float room = pass.in.room_c;
    if (!settings.frost_protection || !known(room)) {
        return false;
    }
    if (state_ != State::Frost && room < settings.frost_room_c) {
        state_ = State::Frost;
    } else if (state_ == State::Frost && room > settings.frost_room_c + kHysteresisK) {
        state_ = State::Idle;
    }
    return state_ == State::Frost;
}

Decision Governor::without_demand(State state, float flow_c) const {
    Decision decision;
    decision.state = state;
    decision.flow_c = flow_c;
    decision.heat = flow_c > kFlowOffC;
    decision.degree_minutes = degree_minutes_;
    return decision;
}

void Governor::update_degree_minutes(const Pass& pass, float demand_c) {
    constexpr float kLowest = -200.0F;  // spec 04, 4.10, step 4
    constexpr float kHighest = 50.0F;
    const float flow = pass.in.boiler.flow_c;
    if (!pass.ch_burning && !burns_.hot_water_interrupts(pass) && known(flow) && demand_c > kFlowOffC) {
        degree_minutes_ =
            limited((((flow - demand_c) * pass.dt_s) / kSecondsPerMinute) + degree_minutes_, kLowest, kHighest);
    }
}

void Governor::update_heating_limit(const Pass& pass, const Settings& settings, float outside_mean_c) {
    constexpr float kSmallestLimitK = 0.01F;  // spec 04, 4.10, step 5
    constexpr float kHysteresisK = 1.0F;
    constexpr float kRoomTooColdK = 1.0F;
    if (!known(pass.in.target_c) || !known(outside_mean_c) || !(settings.heating_limit_k > kSmallestLimitK) ||
        pass.error_k > kRoomTooColdK) {
        heating_limited_ = false;
        return;
    }
    const float limit = pass.in.target_c - settings.heating_limit_k;
    heating_limited_ = heating_limited_ ? !(outside_mean_c < limit - kHysteresisK) : limit < outside_mean_c;
}

bool Governor::too_warm_for_long(const Pass& pass) {
    constexpr float kTooWarmK = -0.5F;  // spec 04, 4.10, step 6
    constexpr std::uint32_t kTooWarmMs = 600'000;
    if (!(pass.error_k <= kTooWarmK)) {
        too_warm_since_.clear();
        return false;
    }
    if (!too_warm_since_.is_set()) {
        too_warm_since_.set(pass.in.now_ms);
        return false;
    }
    return too_warm_since_.elapsed_ms(pass.in.now_ms) >= kTooWarmMs;
}

Transition Governor::next_state(const Pass& pass, const Settings& settings, float demand_c) {
    constexpr float kSmallestLiftK = 3.0F;  // spec 04, 4.10, step 6
    // false if one of the two is NaN
    const bool wanted = pass.in.target_c + kSmallestLiftK < demand_c && !heating_limited_ && !coasting_;
    const bool too_warm = too_warm_for_long(pass);
    if (state_ == State::Idle) {
        return {wanted && !(pass.error_k < kWarmEnoughK) ? State::Demand : State::Idle};
    }
    if (state_ == State::Defrost) {
        return {defrost_.active(pass.in.now_ms) ? State::Defrost : State::Demand};
    }
    if (state_ == State::Frost || !wanted || too_warm) {
        return {State::Idle};
    }
    if (state_ == State::OffLock) {
        return {after_off_lock(pass.in.now_ms, settings)};
    }
    if (state_ == State::PulseOn || state_ == State::PulseOff) {
        return after_pulse(pass, settings, demand_c);
    }
    return {after_demand(pass, settings, demand_c)};
}

State Governor::after_demand(const Pass& pass, const Settings& settings, float demand_c) {
    constexpr float kSmallestSteadyLiftK = 5.0F;  // spec 04, 4.11
    const std::uint32_t now = pass.in.now_ms;
    if (defrost_.active(now)) {
        return State::Defrost;
    }
    if (pass.ch_burning) {
        return burns_.burn_ms(now) < settings.min_burn_s * kMsInSecond ? State::BurnHold : State::Demand;
    }
    if (burns_.short_burn_just_ended(now, settings.min_burn_s)) {
        off_lock_start_.set(now);
        return State::OffLock;
    }
    if (settings.pulse_at_low_load && pass.in.boiler.on_off_control_allowed &&
        burns_.steady_flow_c() > settings.emitter_base_c + kSmallestSteadyLiftK &&
        pulse_.enters(now, load(settings, demand_c))) {
        return State::PulseOn;
    }
    return burn_hold_needs_flame_ ? State::Demand : state_;
}

State Governor::after_off_lock(std::uint32_t now_ms, const Settings& settings) const {
    constexpr std::uint32_t kLongestPauseFactor = 3;  // spec 04, H1 `LOCK_MAX_FACTOR`
    const std::uint32_t shortest_ms = settings.min_off_s * kMsInSecond;
    const std::uint32_t pause_ms = off_lock_start_.elapsed_ms(now_ms);
    const bool cooled_down = pause_ms >= shortest_ms && degree_minutes_ <= -settings.release_degree_minutes;
    const bool too_long = pause_has_a_maximum_ && pause_ms >= shortest_ms * kLongestPauseFactor;
    return cooled_down || too_long ? State::Demand : State::OffLock;
}

Transition Governor::after_pulse(const Pass& pass, const Settings& settings, float demand_c) {
    constexpr float kSmallestSteadyLiftK = 2.0F;  // spec 04, 4.10, table
    if (!pass.in.boiler.on_off_control_allowed ||
        !(burns_.steady_flow_c() > settings.emitter_base_c + kSmallestSteadyLiftK)) {
        return {State::Demand};
    }
    return pulse_.step(state_, {pass.in.now_ms, load(settings, demand_c), pass.ch_burning, burns_.starts_this_hour()},
                       settings);
}

float Governor::load(const Settings& settings, float demand_c) const {
    return (demand_c - settings.emitter_base_c) / (burns_.steady_flow_c() - settings.emitter_base_c);
}

float Governor::target_flow(const Pass& pass, float demand_c) const {
    constexpr float kPulseLiftK = 2.0F;  // spec 04, 4.10, step 9
    if (state_ == State::BurnHold) {
        return burn_hold_flow(pass, demand_c, burns_.burns_very_short());
    }
    if (state_ == State::PulseOn) {
        const float lowest = known(burns_.lowest_flow_c()) ? burns_.lowest_flow_c() : burns_.steady_flow_c();
        return std::max(demand_c + kPulseLiftK, lowest);
    }
    return state_ == State::Defrost && known(last_flow_c_) ? last_flow_c_ : demand_c;
}

float Governor::below_condensing_guard(const Pass& pass, const Settings& settings, float demand_c, float flow_c) {
    const float return_mean = burns_.return_mean_c();
    if (settings.appliance != Appliance::CondensingGas || !(settings.condensing_return_c > 0.0F) ||
        !known(return_mean) || !known(demand_c)) {
        return flow_c;
    }
    const float limit =
        condensing_.limit({pass.in.now_ms, demand_c, pass.error_k, return_mean, settings.condensing_return_c});
    return limit < flow_c ? limit : flow_c;
}

bool Governor::needs_ramp(const Settings& settings) const {
    // While pulsing the high setpoint has to come at once, except with a heat pump (spec 04, 4.10, step 11).
    return state_ == State::Demand || (state_ == State::PulseOn && settings.appliance == Appliance::HeatPump);
}

float Governor::ramped(const Pass& pass, const Settings& settings, float flow_c) const {
    constexpr float kGentleHours = 48.0F;  // spec 04, 4.10, step 11, also all below
    constexpr float kGentleRamp = 1.0F;
    constexpr float kFarTooColdK = 2.0F;
    constexpr float kWaterIsWarmC = 20.0F;
    constexpr float kFallFactor = -3.0F;

    const bool broken_in = demand_hours_ >= kGentleHours;
    if (pass.error_k > kFarTooColdK && settings.appliance != Appliance::HeatPump && broken_in) {
        return flow_c;
    }
    const float water = pass.in.boiler.flow_c;
    const float first = water > kWaterIsWarmC ? std::min(water, flow_c) : flow_c;
    const float start = known(last_flow_c_) ? last_flow_c_ : first;
    const bool gentle = !broken_in || (pass.in.heat_pump_likely && settings.appliance == Appliance::CondensingGas);
    const float ramp = gentle ? std::min(settings.ramp_k_per_min, kGentleRamp) : settings.ramp_k_per_min;
    const float rise = (ramp * pass.dt_s) / kSecondsPerMinute;
    return start + limited(flow_c - start, rise * kFallFactor, rise);
}

}  // namespace ot3::hybrid
