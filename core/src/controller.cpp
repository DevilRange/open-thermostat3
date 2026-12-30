#include "ot3/controller.h"

#include <limits>
#include <optional>

namespace ot3::control {

Controller::Controller(const Deviations& deviations)
    : deviations_(deviations), filter_(deviations), band_(deviations), limits_(deviations) {}

void Controller::take_over(const Orders& orders) {
    mode_ = orders.mode;
    hot_water_enabled_ = orders.hot_water.enabled;
    filter_.set_factor(orders.heating.room_filter_factor);
    pid_.set_gains(orders.heating.pid);
    limits_.set_user_limits(orders.heating.ch_min_c, orders.heating.ch_max_c);
    limits_.set_pid_floor(orders.heating.pid_floor_c);
    if (deviations_.bounds_follow_settings) {
        pid_.set_bounds(limits_.pid_bounds());
    }
}

void Controller::run(std::uint32_t now_ms, const Orders& orders, const LinkState& link, HybridPort& hybrid) {
    if (orders.room.valid || deviations_.works_without_room_value) {
        set_flow(now_ms, orders, link, hybrid);
    }
    const bool cooling_possible =
        mode_.cooling && link.cooling_supported && filter_.known() && !hybrid_call_ && !link.lost;
    cooling_.step(now_ms, cooling_possible, filter_.value(), link.room_target_c);
}

void Controller::set_flow(std::uint32_t now_ms, const Orders& orders, const LinkState& link, HybridPort& hybrid) {
    if (orders.room.valid) {
        algorithm_ = orders.heating.algorithm;  // without a room value none of them runs
        filter_.step(orders.room.raw_c);
    }
    if (deviations_.hybrid_call_each_pass) {
        hybrid_call_ = false;
    }
    const HybridRequest pass{
        .room_sensor = hybrid::RoomSensorNumber(orders.room_sensor_changes),
        .now_ms = now_ms,
        .room_c = filter_.value(),
        .target_c = link.room_target_c,
        .outside_c = orders.outside_c,
        .heating_enabled = mode_.ch_enable,
    };
    const float wanted_c = wanted_flow(pass, orders, link.lost, hybrid);
    flow_c_ = limits_.apply(wanted_c);
    protect_burner(wanted_c, orders, link, hybrid.calibration_active(), now_ms);
}

void Controller::protect_burner(float wanted_c, const Orders& orders, const LinkState& link, bool calibrating,
                                std::uint32_t now_ms) {
    if (orders.heating.burner_protection.left_out) {
        return;
    }
    const ProtectionPass pass{
        .now_ms = now_ms,
        .algorithm = algorithm_,
        .wanted_c = wanted_c,
        .flow_c = flow_c_,
        .lowest_c = pid_.bounds().lower_c,
        .highest_c = pid_.bounds().upper_c,
        .target_c = link.room_target_c,
        .room_c = filter_.known() ? filter_.value() : std::numeric_limits<float>::quiet_NaN(),
        .switch_on_k = orders.heating.band.bottom_k,
        .switch_off_k = orders.heating.band.top_k,
        .boiler = link.burn,
        .conditions =
            {
                .heating_enabled = mode_.ch_enable,
                .manual = mode_.manual,
                .calibrating = calibrating,
                .link_lost = link.lost,
                .status_is_old = link.status_is_old,
                .boiler_fault = link.boiler_fault,
                .boiler_cools = link.cooling_supported,
                .builtin_sensor_stands_in = orders.room_fallback.active,
                .early_start = orders.early_start,
            },
    };
    const std::optional<ProtectionLevel> level = protection_level(orders.heating.burner_protection);
    ProtectionState state{.is_on = level.has_value(), .is_held_back = false, .notes = {}};
    if (!level.has_value()) {
        protection_ = {};  // nothing from before may go on after it was off
    } else if (protection_.holds_back(pass, *level, state.notes)) {
        state.is_held_back = true;
        flow_c_ = kIdleFlowC;
    }
    if (diary_ != nullptr) {
        diary_->follow(pass, state);
    }
}

float Controller::wanted_flow(const HybridRequest& pass, const Orders& orders, bool link_lost, HybridPort& hybrid) {
    if (!filter_.known()) {
        return flow_without_room(link_lost);
    }
    if (hybrid.calibrating(pass.now_ms, link_lost)) {
        return hybrid.calibration_flow();
    }
    if (link_lost) {
        return limits_.off_if_idle(kIdleFlowC);
    }
    if (mode_.ch_enable) {
        return mode_.manual ? mode_.manual_setpoint_c : algorithm_flow(pass, orders, hybrid);
    }
    if (algorithm_ != Algorithm::Hybrid || mode_.manual) {
        return limits_.off_if_idle(kIdleFlowC);
    }
    const float frost_flow_c = hybrid.flow_setpoint(pass);
    hybrid_call_ = frost_flow_c > kIdleFlowC;
    return limits_.off_if_idle(frost_flow_c);
}

/// Only manual mode and the fail-safe can heat then (spec 01, 8.4).
float Controller::flow_without_room(bool link_lost) const {
    constexpr float kNoHeating =
        std::numeric_limits<float>::quiet_NaN();  // unlike the idle value never lifted to chMin
    const bool heats = !link_lost && mode_.ch_enable && mode_.manual;
    return heats ? mode_.manual_setpoint_c : kNoHeating;
}

float Controller::algorithm_flow(const HybridRequest& pass, const Orders& orders, HybridPort& hybrid) {
    switch (algorithm_) {
        case Algorithm::Curve:
            return band_.flow_setpoint(pass.target_c, pass.room_c, orders.curve_outside.value_c, orders.heating.band);
        case Algorithm::ConstantFlow:
            return band_.flow_setpoint(pass.target_c, pass.room_c, 0.0F, orders.heating.band);
        case Algorithm::Hybrid:
            return limits_.off_if_idle(hybrid.flow_setpoint(pass));
        default:
            return limits_.off_if_idle(pid_.step(pass.target_c, pass.room_c));
    }
}

void Controller::set_boiler_limits(const BoilerLimits& boiler) {
    limits_.set_boiler_limits(boiler);
    pid_.set_bounds(limits_.pid_bounds());
}

Requests Controller::requests(const HybridPort& hybrid) const {
    return decide_requests({
        .mode = mode_,
        .algorithm = algorithm_,
        .flow_c = flow_c_,
        .hybrid_call = hybrid_call_,
        .hybrid_uses_outside = hybrid.uses_outside(),
        .hybrid_heating_limited = hybrid.heating_limited(),
        .cooling_called = cooling_.called(),
        .hot_water_enabled = hot_water_enabled_,
    });
}

}  // namespace ot3::control
