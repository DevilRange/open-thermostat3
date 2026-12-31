#include "screen_part.h"

#include <esp_log.h>

#include <algorithm>
#include <string_view>

#include "ot3/board/time.h"
#include "ot3/boiler_faults.h"
#include "ot3/flow_limits.h"
#include "ot3/heating_action.h"
#include "ot3/ot_boiler.h"
#include "ot3/room_limits.h"
#include "ot3/settings_requests.h"
#include "reserved_memory.h"
#include "settings_mapping.h"

namespace ot3::app {
namespace {

using settings::Id;

std::string_view name_of(screen::HeatingMode mode) {
    switch (mode) {
        case screen::HeatingMode::Heat:
            return "heat";
        case screen::HeatingMode::Cool:
            return "cool";
        case screen::HeatingMode::Manual:
            return "manual";
        case screen::HeatingMode::Off:
            break;
    }
    return "off";
}

screen::HeatingMode shown_mode(control::HeatingMode mode) {
    switch (mode) {
        case control::HeatingMode::Heat:
            return screen::HeatingMode::Heat;
        case control::HeatingMode::Cool:
            return screen::HeatingMode::Cool;
        case control::HeatingMode::Manual:
            return screen::HeatingMode::Manual;
        case control::HeatingMode::Off:
            break;
    }
    return screen::HeatingMode::Off;
}

screen::SensorSource shown_source(control::RoomSource source) {
    switch (source) {
        case control::RoomSource::Pushed:
            return screen::SensorSource::Mqtt;
        case control::RoomSource::Ble:
            return screen::SensorSource::Bluetooth;
        case control::RoomSource::External:
            return screen::SensorSource::External;
        case control::RoomSource::Builtin:
            break;
    }
    return screen::SensorSource::BuiltIn;
}

control::RoomSource stored_source(screen::SensorSource source) {
    switch (source) {
        case screen::SensorSource::Mqtt:
            return control::RoomSource::Pushed;
        case screen::SensorSource::Bluetooth:
            return control::RoomSource::Ble;
        case screen::SensorSource::External:
            return control::RoomSource::External;
        case screen::SensorSource::BuiltIn:
            break;
    }
    return control::RoomSource::Builtin;
}

screen::WifiScan shown_scan(network::Status::Scan scan) {
    switch (scan) {
        case network::Status::Scan::Running:
            return screen::WifiScan::Running;
        case network::Status::Scan::Done:
            return screen::WifiScan::Done;
        case network::Status::Scan::None:
            break;
    }
    return screen::WifiScan::None;
}

screen::WifiTrouble shown_trouble(network::WifiTrouble trouble) {
    switch (trouble) {
        case network::WifiTrouble::NotFound:
            return screen::WifiTrouble::NotFound;
        case network::WifiTrouble::CheckPassword:
            return screen::WifiTrouble::CheckPassword;
        case network::WifiTrouble::None:
            break;
    }
    return screen::WifiTrouble::None;
}

screen::WifiKeeping shown_keeping(network::Status::Keeping keeping) {
    switch (keeping) {
        case network::Status::Keeping::Storing:
            return screen::WifiKeeping::Storing;
        case network::Status::Keeping::Failed:
            return screen::WifiKeeping::Failed;
        case network::Status::Keeping::Stored:
            break;
    }
    return screen::WifiKeeping::Stored;
}

/// By the chosen sensor or by the one that stands in for it. An old value of a sensor that was chosen before is none.
bool is_room_known(const control::RoomState& room) {
    return room.ready && !room.failed;
}

screen::BoilerLink shown_link(const BoilerState& boiler, std::uint32_t now_ms) {
    if (is_boiler_lost(boiler, now_ms)) {
        return screen::BoilerLink::Lost;
    }
    return shown_connection(boiler, now_ms) == link::Connection::None ? screen::BoilerLink::Silent
                                                                      : screen::BoilerLink::Answering;
}

/// The lowest value if the value is NaN, for which std::clamp is not made.
float limited(float value, float lowest, float highest) {
    return std::max(lowest, std::min(value, highest));
}

/// Highest flow setpoint with the user's CH max and a boiler with these limits.
float highest_flow(const control::HeatingSettings& heating, const control::BoilerLimits& boiler) {
    control::FlowLimits limits{Deviations{}};
    limits.set_user_limits(heating.ch_min_c, heating.ch_max_c);
    limits.set_boiler_limits(boiler);
    return static_cast<float>(limits.cap());
}

}  // namespace

ScreenActions::ScreenActions(SettingsPart& settings, PlanPart& plan, network::Network& network,
                             BluetoothPart& bluetooth, RestartRequest& restart)
    : settings_(settings.values()),
      storage_(settings),
      plan_(plan),
      network_(network),
      bluetooth_(bluetooth),
      restart_(restart),
      schedule_(settings_, plan, reserved::schedule_points()) {}

void ScreenActions::set_heating_mode(screen::HeatingMode mode) {
    settings::set_heating_mode(settings_, name_of(mode));
}

void ScreenActions::set_room_target(float target_c) {
    plan_.set_setpoint(settings::kept_within_room_limits(settings_, target_c));
}

void ScreenActions::set_water_on(bool on) {
    settings::set_hot_water_mode(settings_, on ? "water" : "off");
}

void ScreenActions::set_sensor_source(screen::SensorSource source) {
    settings_.set<Id::TempSource>(static_cast<std::int32_t>(stored_source(source)));
}

void ScreenActions::set_bluetooth_sensor(std::string_view address) {
    if (!settings_.set(Id::BleSensorAddr, address)) {
        ESP_LOGE("screen", "no room for the address of the sensor");
    }
}

void ScreenActions::reset(screen::ResetKind kind) {
    if (kind == screen::ResetKind::RestartOnly) {
        restart();
        return;
    }
    if (!storage_.is_stored()) {
        storage_.erase_everything();
        restart();
        return;
    }
    if (kind == screen::ResetKind::Everything || kind == screen::ResetKind::Settings) {
        storage_.reset();
    }
    if (kind == screen::ResetKind::Everything || kind == screen::ResetKind::Wifi) {
        network_.forget_wifi();
    }
    restart();
}

bool ScreenActions::start_bluetooth_scan() {
    return bluetooth_.start_search(board::now_ms());
}

void ScreenActions::restart() {
    constexpr std::uint32_t kMessageMs = 3'000;
    restart_.ask(board::now_ms(), kMessageMs);
}

screen::View screen_view(const settings::Settings& settings, const control::Orders& orders,
                         const network::Status& network) {
    constexpr float kLowestFlow = 10.0F;
    // The limits of the boiler do not count here: they come later than a new CH max.
    constexpr control::BoilerLimits kWidest{.ch_upper_c = 100, .max_setpoint_c = 100};
    const control::ControlSettings wanted = control_settings(settings);
    const settings::RoomLimits room_limits = settings::room_limits(settings);
    screen::View view;
    view.heating = {
        .mode = shown_mode(wanted.heating.mode),
        .room_c = orders.room.valid ? orders.room.raw_c : screen::kUnknown,
        .room_target_c = wanted.heating.room_setpoint_c,
        .room_target_min_c = room_limits.lowest_c,
        .room_target_max_c = room_limits.highest_c,
        .room_target_step_c = settings.get<Id::RoomSpStep>(),
        .flow_target_c = limited(wanted.heating.manual_setpoint_c, kLowestFlow, highest_flow(wanted.heating, kWidest)),
        .flow_target_max_c = highest_flow(wanted.heating, {}),
    };
    view.water.is_on = wanted.hot_water.enabled;
    view.water.target_c = wanted.hot_water.setpoint_c;
    view.water.target_min_c = link::kDhwSetpointChoice.lower_c;
    view.water.target_max_c = link::kDhwSetpointChoice.upper_c;
    view.room_sensor = {
        .source = shown_source(wanted.sensors.room_source),
        .works = is_room_known(orders.room),
        .on_fallback = orders.room_fallback.active,
    };
    const display::LightSettings light = light_settings(settings);
    view.display = {
        .brightness = light.active_brightness,
        .dimmed_brightness = light.dimmed_brightness,
        .dim_after_s = light.dim_after_s,
        .off_after_s = light.off_after_s,
    };
    view.bluetooth.stored_address = settings.get<Id::BleSensorAddr>();
    view.schedule.is_on = settings.get<Id::ScheduleEn>();
    view.system.may_sleep = !settings.get<Id::SleepDisable>();
    view.network = {
        .station_address = network.station_address,
        .setup_address = network.setup_address,
        .stored_name = network.stored_name,
    };
    view.wifi = {
        .scan = shown_scan(network.scan),
        .trouble = shown_trouble(network.trouble),
        .keeping = shown_keeping(network.keeping),
        .found = network.found,
        .needs_password = network.needs_password,
    };
    return view;
}

void show_boiler(screen::View& view, const settings::Settings& settings, const BoilerState& boiler,
                 std::uint32_t now_ms) {
    const link::BoilerModel& model = boiler.model;
    const LinkNow now{.boiler_lost = is_boiler_lost(boiler, now_ms), .cooling_requested = boiler.requests.cooling};
    view.heating.flow_c = link::told_number(model.flow_c);
    if (boiler.flow_cap_c.has_value()) {
        view.heating.flow_target_max_c = *boiler.flow_cap_c;
    }
    view.water.temperature_c = link::told_number(model.dhw_c);
    view.water.is_heating = hot_water_action(settings.get<Id::DhwMode>(), model, now) == "heating";
    view.boiler = {
        .link = shown_link(boiler, now_ms),
        .can_cool = model.cooling_supported,
        .activity = heating_action(settings.get<Id::ChMode>(), model, now),
        .fault = model.fault,
        .service = model.diagnostic,
    };
}

screen::PauseView shown_pause(const control::BurnerReport& report) {
    using control::PauseReason;
    if (!is_paused(report)) {
        return {};
    }
    const bool is_resting = report.phase == control::BurnerPhase::Resting;
    // The burn is the reason of a rest only; a wait after it has the reason of the present.
    const PauseReason reason = is_resting ? report.pause.reason : PauseReason::LowDemand;
    screen::PauseView pause{
        .phase = text_of(report.phase),
        .reason = text_of(reason),
        .minutes_left = static_cast<std::uint16_t>(minutes_left(report)),
        .last_burn_min = {},
    };
    if (reason == PauseReason::LastBurn) {
        pause.last_burn_min = report.pause.burn_minutes;
    }
    return pause;
}

TroubleLine screen_trouble(const BoilerState& boiler, const control::Orders& orders, const network::Status& network,
                           OwnTroubleSigns ours, std::uint32_t now_ms) {
    ours.builtin_stands_in = orders.room_fallback.active;
    const link::BoilerModel& model = boiler.model;
    const TroubleSigns signs = {
        .boiler_lost = is_boiler_lost(boiler, now_ms),
        .boiler_fault = model.fault,
        .boiler_service = model.diagnostic,
        .room_is_known = is_room_known(orders.room),
        .mqtt_in_use = network.mqtt_in_use,
        .mqtt_connected = network.mqtt_connected,
    };
    const BoilerFaults faults(model.fault_flags);
    return {first_trouble(signs, ours),
            {.fault_code = model.oem_fault, .faults = faults.text(), .mqtt_error = network.mqtt_error}};
}

}  // namespace ot3::app
