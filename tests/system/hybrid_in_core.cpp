#include "hybrid_in_core.h"

#include <algorithm>
#include <cmath>

#include "flow_bounds.h"
#include "ot3/elapsed.h"

namespace ot3::sim {

void HybridInCore::restart() {
    algorithm_ = hybrid::Algorithm{settings_, deviations_};
    algorithm_.restore(saved_);
    saved_ms_ = 0;
    has_decided_ = false;
    assist_k_ = 0.0;
    guard_c_ = hybrid::kNoValue;
    last_flow_c_ = hybrid::kNoValue;
    boiler_ = nullptr;
}

/// The first question of every control pass. If something else decided in the last one, Hybrid only lets time pass.
bool HybridInCore::calibrating(std::uint32_t now_ms, bool /*link_lost*/) {
    if (!has_decided_) {
        algorithm_.skip(now_ms);
        assist_k_ = 0.0;
        assist_ms_ = now_ms;
    }
    has_decided_ = false;
    return false;
}

/// The core does not show what the reach assist has added, so it is added up here (spec 04, 4.13, "Ours").
void HybridInCore::follow_assist(const control::HybridRequest& request) {
    constexpr double kPerMinuteK = 0.1;
    constexpr double kMsPerMinute = 60'000.0;
    constexpr double kWarmEnoughK = 0.3;
    const double step_k = kPerMinuteK * static_cast<double>(request.now_ms - assist_ms_) / kMsPerMinute;
    assist_ms_ = request.now_ms;
    if (!request.heating_enabled || !deviations_.reach_assist_is_temporary) {
        assist_k_ = 0.0;  // the original writes it into the learned flow
    } else if (algorithm_.result().reach_assist) {
        const hybrid::LearnedValues learned = algorithm_.learned();
        const float base_c = std::isfinite(learned.design_flow_c) ? learned.design_flow_c : settings_.flow_at_design_c;
        assist_k_ = std::max(assist_k_, std::min(assist_k_ + step_k, kHighestDesignC - static_cast<double>(base_c)));
    } else if (static_cast<double>(request.target_c - request.room_c) < kWarmEnoughK) {
        assist_k_ = std::max(assist_k_ - step_k, 0.0);
    }
}

/// The core only says that the guard acts. The flow is at the guard as soon as it has stopped rising or falling. In a
/// pause it is still remembered. At the highest flow setpoint the flow does not tell where the guard is: that limit
/// comes after it, and the guard may be anywhere above (spec 04, 4.10, step 10).
void HybridInCore::follow_guard(float flow_c) {
    const hybrid::Decision& decision = algorithm_.result().decision;
    if (!(static_cast<double>(flow_c) > kIdleFlowC)) {
        last_flow_c_ = hybrid::kNoValue;
        return;
    }
    const bool at_the_limit = settings_.ch_max_c > 0.0F && flow_c >= settings_.ch_max_c;
    if (!decision.condensing_guard || at_the_limit) {
        guard_c_ = hybrid::kNoValue;
    } else if (flow_c == last_flow_c_) {
        guard_c_ = flow_c;
    }
    last_flow_c_ = flow_c;
}

void HybridInCore::prepare(const BoilerSide& boiler, std::int8_t hour, std::uint32_t now_ms) {
    constexpr std::uint32_t kSaveMs = 3'600'000;
    boiler_ = &boiler;
    hour_ = hour;
    const float cap_c = boiler.controller().limits().cap();
    if (cap_c != settings_.ch_max_c) {
        settings_.ch_max_c = cap_c;
        algorithm_.apply(settings_);
    }
    if (has_elapsed(now_ms, saved_ms_, kSaveMs)) {
        saved_ms_ = now_ms;
        saved_ = algorithm_.learned();
    }
}

float HybridInCore::flow_setpoint(const control::HybridRequest& request) {
    if (boiler_ == nullptr) {
        return kIdleFlowC;
    }
    const link::OpenThermLink& link = boiler_->link();
    const link::BoilerModel& boiler = link.boiler;
    const link::Capability return_state = link.capabilities.state(link::data_id::kReturnTemperature);
    const hybrid::Inputs inputs{
        .room_sensor = request.room_sensor,
        .now_ms = request.now_ms,
        .room_c = request.room_c,
        .target_c = request.target_c,
        .outside_c = request.outside_c,
        .boiler = hybrid::boiler_sample(
            {.flow_c = boiler.flow_c.value,
             .return_c = boiler.return_c.value,
             .return_usable = return_state == link::Capability::Probing || return_state == link::Capability::Supported,
             .modulation_percent = boiler.modulation_percent,
             .capacity_kw = boiler.capacity_kw,
             .min_modulation_percent = boiler.min_modulation_percent,
             .pump_control_off = boiler.low_load,
             .flame = boiler.flame,
             .ch_active = boiler.ch_active,
             .hot_water_active = boiler.dhw_active}),
        .hour = hour_,
        .heating_enabled = request.heating_enabled,
        .heat_pump_likely = link.health.counters().heat_pump_likely,
    };
    const float flow_c = hybrid::flow_setpoint(algorithm_.step(inputs).decision);
    has_decided_ = true;
    follow_assist(request);
    follow_guard(flow_c);
    return flow_c;
}

HybridMemory HybridInCore::memory() const {
    const hybrid::LearnedValues learned = algorithm_.learned();
    const bool has_design = std::isfinite(learned.design_flow_c);
    return {.trim_k = learned.trim_integral_k,
            .design_flow_c = has_design ? learned.design_flow_c : settings_.flow_at_design_c,
            .lowest_flow_c = learned.lowest_flow_c,
            .steady_flow_c = learned.steady_flow_c,
            .outside_short_c = algorithm_.result().outside_now_c,
            .outside_long_c = algorithm_.result().outside_mean_c,
            .assist_k = static_cast<float>(assist_k_),
            .assists = algorithm_.result().reach_assist,
            .guard_c = guard_c_,
            .on_fallback = algorithm_.result().on_fallback};
}

HybridPhase HybridInCore::phase() const {
    if (algorithm_.result().decision.heating_limited) {
        return HybridPhase::Limited;
    }
    switch (algorithm_.result().decision.state) {
        case hybrid::State::Demand:
        case hybrid::State::Frost:
        case hybrid::State::Defrost:
            return HybridPhase::Heats;
        case hybrid::State::BurnHold:
            return HybridPhase::Holds;
        case hybrid::State::PulseOn:
        case hybrid::State::PulseOff:
            return HybridPhase::Pulses;
        case hybrid::State::OffLock:
            return HybridPhase::Waits;
        case hybrid::State::Idle:
            break;
    }
    return HybridPhase::Rests;
}

}  // namespace ot3::sim
