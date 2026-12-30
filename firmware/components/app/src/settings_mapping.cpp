#include "settings_mapping.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string_view>

#include "ot3/room_limits.h"
#include "ot3/sensors_ble_packet.h"
#include "ot3/weather_request.h"

namespace ot3::app {
namespace {

using settings::Id;
using settings::Settings;

control::HeatingMode heating_mode(std::string_view name) {
    if (name == "heat") {
        return control::HeatingMode::Heat;
    }
    if (name == "manual") {
        return control::HeatingMode::Manual;
    }
    return name == "cool" ? control::HeatingMode::Cool : control::HeatingMode::Off;
}

/// Every unknown number means PID (specs/01, 4.5).
control::Algorithm algorithm(std::uint8_t number) {
    return number <= static_cast<std::uint8_t>(control::Algorithm::Hybrid) ? static_cast<control::Algorithm>(number)
                                                                           : control::Algorithm::Pid;
}

control::HeatingSettings heating(const Settings& settings) {
    return {
        .mode = heating_mode(settings.get<Id::ChMode>()),
        .algorithm = algorithm(settings.get<Id::HeatingAlgo>()),
        .room_setpoint_c = settings::kept_within_room_limits(settings, settings.get<Id::RoomSp>()),
        .pid = {.kp = settings.get<Id::PidKp>(), .ki = settings.get<Id::PidKi>()},
        .band =
            {
                .top_k = settings.get<Id::HysteresisTop>(),
                .bottom_k = settings.get<Id::HysteresisBot>(),
                .curve_offset_c = settings.get<Id::CurveOffset>(),
                .curve_slope = settings.get<Id::CurveSlope>(),
            },
        .ch_min_c = settings.get<Id::ChMin>(),
        .ch_max_c = settings.get<Id::ChLimit>(),
        .pid_floor_c = settings.get<Id::PidFloor>(),
        .manual_setpoint_c = settings.get<Id::ManualSetpoint>(),
        .heat_on_sensor_failure = settings.get<Id::HeatSensFail>(),
        .sensor_failure_setpoint_c = settings.get<Id::SensorFailSp>(),
        .room_filter_factor = settings.get<Id::RoomTempFilter>(),
        .burner_protection =
            {
                .level = static_cast<std::uint8_t>(settings.get<Id::BurnerProt>()),
                .rest_minutes = static_cast<std::uint8_t>(settings.get<Id::BpRest>()),
                .limit_k = settings.get<Id::BpLimit>(),
            },
    };
}

control::SensorSettings sensors(const Settings& settings) {
    return {
        .room_source = static_cast<control::RoomSource>(settings.get<Id::TempSource>()),
        .ble_address = sensors::usable_address(settings.get<Id::BleSensorAddr>()),
        .outside_source = static_cast<control::OutsideSource>(settings.get<Id::OutTempSrc>()),
        .room_offset_steps = static_cast<std::int8_t>(settings.get<Id::IntSensOffs>()),
        .outside_offset_steps = static_cast<std::int8_t>(settings.get<Id::ExtSensOffs>()),
        .use_feels_like = settings.get<Id::UsePerceivTemp>(),
        .weather_is_incomplete = !weather::what_is_missing(settings).empty(),
        .fallback_to_builtin = settings.get<Id::SensorFallback>(),
        .fault_change_threshold_k = settings.get<Id::OwFaultThrsh>(),
        .fault_count_ignore = static_cast<std::uint8_t>(settings.get<Id::OwFaultCntIgn>()),
    };
}

float learned_or_none(float stored_c) {
    constexpr float kNothingLearnedC = 1.0F;
    return stored_c > kNothingLearnedC ? stored_c : hybrid::kNoValue;
}

template <Id kId>
void set_if_known(Settings& settings, float value) {
    if (std::isfinite(value)) {
        settings.set<kId>(value);
    }
}

void copy(std::string_view text, TimeSettings::Text& target) {
    target = {};
    std::ranges::copy(text.substr(0, target.size() - 1), target.begin());
}

}  // namespace

control::ControlSettings control_settings(const Settings& settings) {
    return {
        .heating = heating(settings),
        .sensors = sensors(settings),
        .hot_water =
            {
                .enabled = settings.get<Id::DhwMode>() == "water",
                .setpoint_c = settings.get<Id::DhwSp>(),
                .legionella_boost = settings.get<Id::LegionellaEn>(),
                .legionella_weekday = static_cast<std::uint8_t>(settings.get<Id::LegionellaDay>()),
            },
        .boiler =
            {
                .master_id = static_cast<std::uint8_t>(settings.get<Id::MemberId>()),
                .max_modulation_percent = static_cast<std::uint8_t>(settings.get<Id::ModLevel>()),
                .repeat_max_modulation = settings.get<Id::LoopMaxModLvl>(),
                .finds_exhaust_format = settings.get<Id::ExhaustOther>(),
            },
    };
}

control::ControlSettings control_settings_for(const Settings& settings, bool reduced_start) {
    control::ControlSettings wanted = control_settings(settings);
    if (reduced_start) {
        wanted.sensors.network_sources_left_out = true;
        wanted.heating.burner_protection = {.left_out = true};
    }
    return wanted;
}

hybrid::Settings hybrid_settings(const Settings& settings) {
    const float emitter_cap_c = settings.get<Id::EmitterCap>();
    return {
        .flow_at_design_c = settings.get<Id::FlowAtDesign>(),
        .emitter_exponent = settings.get<Id::EmitExp>(),
        .outside_filter_h = settings.get<Id::OutFilterH>(),
        .building_time_constant_h = settings.get<Id::BldTimeConstH>(),
        .trim_limit_k = settings.get<Id::TrimAuth>(),
        .trim_gain = settings.get<Id::KpBase>(),
        .fallback_kp = settings.get<Id::PidKp>(),
        .fallback_ki = settings.get<Id::PidKi>(),
        .min_burn_s = static_cast<std::uint16_t>(settings.get<Id::MinBurnSec>()),
        .min_off_s = static_cast<std::uint16_t>(settings.get<Id::MinOffSec>()),
        .max_cycles_per_h = static_cast<std::uint8_t>(settings.get<Id::MaxCyclesH>()),
        .release_degree_minutes = settings.get<Id::DmRelease>(),
        .ramp_k_per_min = settings.get<Id::RampLimit>(),
        .condensing_return_c = settings.get<Id::CondTarget>(),
        .heating_limit_k = settings.get<Id::HeatLimitD>(),
        .emitter_cap_c = emitter_cap_c,
        .boiler_floor_c = settings.get<Id::BoilerFloor>(),
        .quick_setback = settings.get<Id::QuickSetback>(),
        .frost_protection = settings.get<Id::FrostProt>(),
        .frost_room_c = settings.get<Id::FrostTemp>(),
        .pulse_at_low_load = settings.get<Id::PwmLowLoad>(),
        .adapt_curve = settings.get<Id::AdaptCurve>(),
        .detect_open_window = settings.get<Id::OpenWindowEn>(),
        .appliance = static_cast<hybrid::Appliance>(settings.get<Id::ApplType>()),
        .emitter_base_c = hybrid::emitter_base(emitter_cap_c),
    };
}

BoilerInput boiler_input(const settings::Settings& settings) {
    BoilerInput input;
    input.hybrid = hybrid_settings(settings);
    input.pulses_at_lowest_power = settings.get<settings::Id::PwmId14Zero>();
    input.logs_words = settings.get<settings::Id::OtPrint>();
    return input;
}

hybrid::LearnedValues learned_values(const Settings& settings) {
    return {
        .design_flow_c = learned_or_none(settings.get<Id::LearnFad>()),
        .trim_integral_k = 0.0F,
        .steady_flow_c = learned_or_none(settings.get<Id::LearnTflow>()),
        .lowest_flow_c = learned_or_none(settings.get<Id::LearnOpv>()),
        .demand_hours = std::max(0.0F, settings.get<Id::LearnDemandH>()),
    };
}

void set_learned_values(Settings& settings, const hybrid::LearnedValues& values) {
    set_if_known<Id::LearnFad>(settings, values.design_flow_c);
    set_if_known<Id::LearnTflow>(settings, values.steady_flow_c);
    set_if_known<Id::LearnOpv>(settings, values.lowest_flow_c);
    set_if_known<Id::LearnDemandH>(settings, values.demand_hours);
}

hybrid::LearnedChanges learned_changes(const Settings& settings, std::uint32_t seen_revision) {
    const hybrid::LearnedValues values = learned_values(settings);
    const auto if_changed = [&](Id id, float value) {
        return settings.changed_since(id, seen_revision) ? std::optional(value) : std::nullopt;
    };
    return {
        .design_flow_c = if_changed(Id::LearnFad, values.design_flow_c),
        .steady_flow_c = if_changed(Id::LearnTflow, values.steady_flow_c),
        .lowest_flow_c = if_changed(Id::LearnOpv, values.lowest_flow_c),
        .demand_hours = if_changed(Id::LearnDemandH, values.demand_hours),
    };
}

void clear_learned_values(Settings& settings) {
    settings.set<Id::LearnFad>(0.0F);
    settings.set<Id::LearnTflow>(0.0F);
    settings.set<Id::LearnOpv>(0.0F);
    settings.set<Id::LearnDemandH>(0.0F);
}

display::LightSettings light_settings(const Settings& settings) {
    return {
        .active_brightness = settings.get<Id::DispActBright>(),
        .dimmed_brightness = settings.get<Id::DispDimBright>(),
        .dim_after_s = settings.get<Id::DispDimTout>(),
        .off_after_s = settings.get<Id::DispOffTout>(),
    };
}

bool may_sleep(const settings::Settings& settings) {
    return !settings.get<settings::Id::SleepDisable>();
}

TimeSettings time_settings(const Settings& settings) {
    TimeSettings result;
    copy(settings.get<Id::Tz>(), result.zone);
    copy(settings.get<Id::SntpSrv1>(), result.servers[0]);
    copy(settings.get<Id::SntpSrv2>(), result.servers[1]);
    copy(settings.get<Id::SntpSrv3>(), result.servers[2]);
    return result;
}

}  // namespace ot3::app
