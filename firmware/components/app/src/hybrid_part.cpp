#include "hybrid_part.h"

#include "ot3/ot_data_id.h"

namespace ot3::app {

void HybridPart::prepare(const BoilerSide& boiler, const control::Orders& orders, const hybrid::Settings& settings,
                         bool pulses_at_lowest_power, std::int8_t local_hour) {
    boiler_ = &boiler;
    hour_ = local_hour;
    room_failed_ = orders.room.failed;
    wants_lowest_power_ = pulses_at_lowest_power;
    has_decided_in_pass_ = false;
    was_asked_in_pass_ = false;
    settings_ = settings;
    settings_.ch_max_c = boiler.controller().limits().cap();
    algorithm_.apply(settings_);
}

hybrid::CalibrationInput HybridPart::calibration_input(std::uint32_t now_ms, bool link_lost) const {
    const link::BoilerModel& boiler = boiler_->link().boiler;
    return {
        .now_ms = now_ms,
        .flow_c = boiler.flow_c.value,
        .modulation_percent = static_cast<float>(boiler.modulation_percent),
        .flame = boiler.flame,
        .ch_active = boiler.ch_active,
        .hot_water_active = boiler.dhw_active,
        .link_lost = link_lost,
    };
}

bool HybridPart::start_calibration(std::uint32_t now_ms) {
    if (boiler_ == nullptr) {
        return false;
    }
    const link::OpenThermLink& link = boiler_->link();
    const bool has_started = low_power_.start_calibration(calibration_input(now_ms, link.presence.is_lost(now_ms)),
                                                          link.health.counters().modulation_limit_ignored, limit_);
    holds_while_pulsing_ = holds_while_pulsing_ && !has_started;
    return has_started;
}

/// The first question of every control pass, whatever controls the heating. Whether Hybrid will decide in this pass is
/// not known yet, so a pass without it is made up for in the next one. After a step nothing may be skipped: that would
/// end the reach assist.
bool HybridPart::calibrating(std::uint32_t now_ms, bool link_lost) {
    if (!decided_) {
        algorithm_.skip(now_ms);
    }
    decided_ = false;
    if (boiler_ == nullptr) {
        return false;
    }
    switch (low_power_.step_calibration(calibration_input(now_ms, link_lost), limit_)) {
        case hybrid::CalibrationStep::Running:
            return true;
        case hybrid::CalibrationStep::Found:
            algorithm_.set_lowest_flow(low_power_.lowest_flow_c());
            break;
        case hybrid::CalibrationStep::LimitIgnored:
            has_found_limit_ignored_ = true;
            break;
        case hybrid::CalibrationStep::NotRunning:
        case hybrid::CalibrationStep::Finished:
            break;
    }
    return false;
}

/// The second question of a pass comes after the control: if Hybrid has not decided then, the pulsing is over.
hybrid::ModulationLimit HybridPart::modulation_limit(const hybrid::ModulationLimit& wanted) {
    if (wanted != users_limit_) {
        users_limit_ = wanted;
        low_power_.change_limit(wanted, limit_);
    }
    if (std::exchange(was_asked_in_pass_, true) && !has_decided_in_pass_) {
        holds_while_pulsing_ = low_power_.hold_while_pulsing(false, limit_);
    }
    return limit_;
}

/// Spec 04b, 4.5. That Hybrid controls and that the boiler answers is clear when it has been asked. What the
/// calibration has just found counts at once.
bool HybridPart::may_pulse_at_lowest_power() const {
    const link::OpenThermLink& link = boiler_->link();
    return wants_lowest_power_ && algorithm_.result().decision.state == hybrid::State::PulseOn &&
           link.capabilities.state(link::data_id::kMaxModulation) == link::Capability::Supported &&
           !link.health.counters().modulation_limit_ignored && !has_found_limit_ignored_;
}

network::HybridFigures HybridPart::figures() const {
    const hybrid::Statistics& statistics = algorithm_.statistics();
    return {
        .starts = statistics.starts(),
        .burn_minutes = statistics.burn_minutes(),
        .mean_burn_s = statistics.mean_burn_s(),
        .room_error_k = statistics.room_error_k(),
        .cool_return_percent = statistics.cool_return_percent(),
    };
}

float HybridPart::flow_setpoint(const control::HybridRequest& request) {
    if (boiler_ == nullptr) {
        return kIdleFlowC;
    }
    decided_ = true;
    has_decided_in_pass_ = true;
    const link::OpenThermLink& link = boiler_->link();
    const link::BoilerModel& boiler = link.boiler;
    const link::Capability return_state = link.capabilities.state(link::data_id::kReturnTemperature);
    const hybrid::Inputs inputs{
        .room_sensor = request.room_sensor,
        .now_ms = request.now_ms,
        .room_c = request.room_c,
        .target_c = request.target_c,
        .outside_c = request.outside_c,
        .boiler = hybrid::boiler_sample({
            .flow_c = boiler.flow_c.value,
            .return_c = boiler.return_c.value,
            .return_usable = return_state == link::Capability::Probing || return_state == link::Capability::Supported,
            .modulation_percent = boiler.modulation_percent,
            .capacity_kw = boiler.capacity_kw,
            .min_modulation_percent = boiler.min_modulation_percent,
            .pump_control_off = boiler.low_load,
            .flame = boiler.flame,
            .ch_active = boiler.ch_active,
            .hot_water_active = boiler.dhw_active,
        }),
        .hour = hour_,
        .sensor_failed = room_failed_,
        .heating_enabled = request.heating_enabled,
        .heat_pump_likely = link.health.counters().heat_pump_likely,
    };
    const float flow_c = hybrid::flow_setpoint(algorithm_.step(inputs).decision);
    holds_while_pulsing_ = low_power_.hold_while_pulsing(may_pulse_at_lowest_power(), limit_);
    return holds_while_pulsing_ ? low_power_.pulse_flow_c(settings_) : flow_c;
}

}  // namespace ot3::app
