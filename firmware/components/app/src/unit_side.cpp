#include "unit_side.h"

#include <esp_app_desc.h>
#include <esp_heap_caps.h>

#include <cmath>
#include <iterator>
#include <string_view>

#include "ot3/board/stm_updater.h"
#include "ot3/board/time.h"
#include "ot3/deviations.h"
#include "ot3/flow_limits.h"
#include "ot3/integral_store.h"
#include "reserved_memory.h"
#include "restart_reason.h"
#include "settings_mapping.h"

namespace ot3::app {
namespace {

network::MemoryReadings read_memory() {
    multi_heap_info_t info{};
    heap_caps_get_info(&info, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    return {
        .free_bytes = static_cast<std::uint32_t>(info.total_free_bytes),
        .largest_block_bytes = static_cast<std::uint32_t>(info.largest_free_block),
        .lowest_free_bytes = static_cast<std::uint32_t>(info.minimum_free_bytes),
    };
}

/// Of the chosen sensor: while the built-in one stands in for it, the room temperature itself is good (F01).
network::RoomSensorReadings::Health health_of(const control::Orders& orders) {
    using Health = network::RoomSensorReadings::Health;
    const control::RoomState& room = orders.room;
    if (room.failed || orders.room_fallback.active) {
        return Health::Failed;
    }
    return room.ready ? Health::Good : Health::Waiting;
}

/// 0 before the first value (B94).
std::uint32_t whole_seconds(std::optional<std::uint32_t> age_ms) {
    constexpr std::uint32_t kPerSecond = 1000;
    return age_ms.value_or(0) / kPerSecond;
}

/// Of the chosen sensor, also while the built-in one stands in for it.
std::optional<std::uint32_t> room_age_ms(control::SettingsPass& sensors, const BluetoothPart& bluetooth,
                                         control::RoomSource source, std::uint32_t now_ms) {
    switch (source) {
        case control::RoomSource::Builtin:
            return sensors.builtin().age_ms(now_ms);
        case control::RoomSource::Pushed:
            return sensors.pushed_room().age_ms(now_ms);
        case control::RoomSource::External:
            return sensors.external().age_ms(now_ms);
        case control::RoomSource::Ble:
            return bluetooth.age_ms(now_ms);
    }
    return std::nullopt;
}

network::RoomSensorReadings read_room_sensor(control::SettingsPass& sensors, const BluetoothPart& bluetooth,
                                             control::RoomSource source, std::uint32_t now_ms) {
    const control::Orders& orders = sensors.orders();
    return {
        .health = health_of(orders),
        .temperature_c = orders.room.valid ? orders.room.raw_c : network::kUnknown,
        .last_seen_s = whole_seconds(room_age_ms(sensors, bluetooth, source, now_ms)),
        .fallback = orders.room_fallback,
        .builtin_c = source == control::RoomSource::Builtin ? std::nullopt : orders.builtin_c,
    };
}

network::HoldReadings read_hold(const schedule::Hold& hold) {
    return {
        .mode = hold.mode(),
        .temperature_c = hold.temperature_c(),
        .until_s = hold.until_s(),
        .left_s = hold.left_s(),
    };
}

/// The limits that the control will have in its next pass. Its own may still be those of before this request.
control::FlowLimits coming_limits(const link::BoilerModel& boiler, const control::HeatingSettings& heating) {
    control::FlowLimits limits(firmware_deviations());
    limits.set_boiler_limits({.ch_upper_c = boiler.ch_upper_c, .max_setpoint_c = boiler.max_ch_setpoint_c});
    limits.set_user_limits(heating.ch_min_c, heating.ch_max_c);
    limits.set_pid_floor(heating.pid_floor_c);
    return limits;
}

/// What Readings::pid_floor_c tells.
float read_pid_floor(const BoilerState& boiler, const settings::Settings& settings) {
    if (!boiler.flow_cap_c.has_value()) {
        return network::kUnknown;
    }
    const control::PidBounds bounds = coming_limits(boiler.model, control_settings(settings).heating).pid_bounds();
    return bounds.off_at_lower ? bounds.lower_c : 0.0F;
}

/// `abilities` has to live as long as the answer.
network::HybridReadings read_hybrid(const BoilerState& boiler, const link::CapabilityMap& abilities) {
    return {
        .result = boiler.hybrid,
        .figures = boiler.hybrid_figures,
        .pulses_at_lowest_power = boiler.pulses_at_lowest_power,
        .looks_like_heat_pump = boiler.heat_pump_likely,
        .modulation_limit_works = !boiler.modulation_limit_ignored,
        .calibrating = boiler.calibrating,
        .hot_water_boost = boiler.hot_water_boost,
        .abilities = &abilities,
    };
}

network::OutsideSourceReadings report(const control::WeatherReport& service, bool is_chosen, std::uint32_t now_ms) {
    const control::OutsideValue value = service.value(false);
    return {
        .enabled = is_chosen,
        .connected = value.valid,
        .warning = false,
        .temperature_c = value.value_c,
        .feels_like_c = service.value(true).value_c,
        .last_seen_s = whole_seconds(service.age_ms(now_ms)),
    };
}

/// A sensor without a "feels like".
network::OutsideSourceReadings report(const control::SensorReading& reading, bool is_chosen,
                                      std::optional<std::uint32_t> age_ms) {
    return {
        .enabled = is_chosen,
        .connected = reading.good,
        .warning = reading.ready && !reading.good,
        .temperature_c = reading.value_c,
        .feels_like_c = reading.value_c,
        .last_seen_s = whole_seconds(age_ms),
    };
}

network::OutsideReadings read_outside(control::SettingsPass& sensors, control::OutsideSource chosen,
                                      std::uint32_t now_ms) {
    using Source = control::OutsideSource;
    const control::Orders& orders = sensors.orders();
    const control::ExternalSensor& wired = sensors.external();
    const control::PushedTemperature& pushed = sensors.pushed_outside();
    return {
        .selected_c = orders.outside_c,
        .curve = orders.curve_outside,
        .wired = report(wired.reading(), chosen == Source::External, wired.age_ms(now_ms)),
        .pushed = report(pushed.reading(now_ms), chosen == Source::Pushed, pushed.age_ms(now_ms)),
        .diyless = report(sensors.diyless_weather(), chosen == Source::Diyless, now_ms),
        .weather_api = report(sensors.weather_api(), chosen == Source::WeatherApi, now_ms),
        .open_weather_map = report(sensors.open_weather_map(), chosen == Source::OpenWeatherMap, now_ms),
    };
}

}  // namespace

void UnitSide::open() {
    desk_.open();
    if (!update_.was_away()) {
        return;
    }
    back_in_use_ = settings::ours_in_use(settings_.values());
    if (back_in_use_.none()) {
        update_.note_away_answered();  // otherwise a setting that the user switches on later would be asked about
    }
}

/// Without those that the user has switched off since.
std::bitset<settings::kCount> UnitSide::still_back_in_use() const {
    return update_.was_away() ? back_in_use_ & settings::ours_in_use(settings_.values())
                              : std::bitset<settings::kCount>{};
}

bool UnitSide::carry_out(Call call, void* job) {
    struct Order {
        Call call;
        void* job;
        network::MainLoop* main;
    };
    Order order{.call = call, .job = job, .main = this};
    return desk_.have_done(
        [](void* pointer) {
            const Order& wanted = *static_cast<const Order*>(pointer);
            wanted.call(wanted.job, *wanted.main);
        },
        &order);
}

network::StmUpdate UnitSide::update_stm32(std::span<const std::uint8_t> program) {
    switch (board::StmUpdater(stm_).install(program)) {
        case board::StmUpdater::Result::Installed:
            return network::StmUpdate::Installed;
        case board::StmUpdater::Result::Busy:
            return network::StmUpdate::Busy;
        case board::StmUpdater::Result::WrongSize:
            return network::StmUpdate::WrongSize;
        case board::StmUpdater::Result::Failed:
            break;
    }
    return network::StmUpdate::Failed;
}

void UnitSide::ask_display(network::DisplayWish wish) {
    switch (wish) {
        case network::DisplayWish::On:
            display_.ask_for(display::Light::Bright);
            break;
        case network::DisplayWish::Dim:
            display_.ask_for(display::Light::Dimmed);
            break;
        case network::DisplayWish::Off:
            display_.ask_for(display::Light::Off);
            break;
    }
}

void UnitSide::restart(std::uint32_t after_ms) {
    restart_.ask(board::now_ms(), after_ms);
}

/// The selected algorithm decides whose the value is, not its size (B14, H14 in specs/01). What fits neither is not
/// taken.
/// The PID and Hybrid would raise a value that is too low without a word.
bool UnitSide::set_integral(float value) {
    const control::HeatingSettings heating = control_settings(settings_.values()).heating;
    const control::FlowLimits limits = coming_limits(boiler_.state().model, heating);
    const auto owner =
        control::integral_owner(value, {.selected = heating.algorithm, .cap_c = limits.cap()}, firmware_deviations());
    if (!owner) {
        return false;
    }
    const bool stays_as_sent = *owner == control::IntegralOwner::Pid
                                   ? value >= limits.pid_bounds().lower_c
                                   : std::fabs(value) <= hybrid_settings(settings_.values()).trim_limit_k;
    if (stays_as_sent) {
        boiler_.set_integral({.value = value, .owner = *owner});
    }
    return stays_as_sent;
}

void UnitSide::set_room_setpoint(float value_c) {
    plan_.set_setpoint(value_c);
}

settings::Refusal UnitSide::hold(const schedule::HoldRequest& wanted) {
    return plan_.request(wanted);
}

bool UnitSide::answer_own_settings(bool reset) {
    if (!settings_.ours_are_stored()) {
        return false;
    }
    if (reset) {
        settings::reset_ours(settings_.values());
    }
    update_.note_away_answered();
    return true;
}

bool UnitSide::act_on_hybrid(network::HybridAction action) {
    switch (action) {
        case network::HybridAction::Calibrate:
            return boiler_.start_calibration(board::now_ms());
        case network::HybridAction::Cancel:
            boiler_.cancel_calibration();
            return true;
        case network::HybridAction::ForgetLearned:
            clear_learned_values(settings_.values());
            boiler_.forget_everything_learned();
            plan_.forget_learned_rate();
            return true;
        case network::HybridAction::HeatWater:
            return control_settings(settings_.values()).hot_water.enabled && boiler_.boost_hot_water(now_ms());
    }
    return false;
}

bool UnitSide::start_bluetooth_scan() {
    return bluetooth_.start_search(board::now_ms());
}

/// Before the first value of the thermometer all of it is zero, as in the original.
void UnitSide::read_bluetooth(network::Readings& target) {
    const sensors::BleThermometer& thermometer = bluetooth_.thermometer();
    const sensors::ThermometerValues& values = thermometer.values();
    bluetooth_loss_ = sensors::LossText(thermometer.statistics());
    // As in the original no voltage means no value yet, except for a thermometer that never tells it.
    const bool has_voltage = values.tells_battery_mv && values.battery_mv != 0;
    const bool has_percent = values.tells_battery_percent && (has_voltage || !values.tells_battery_mv);
    target.bluetooth = {
        .signal_dbm = thermometer.rssi_dbm(),
        .battery_mv = has_voltage ? std::optional(values.battery_mv) : std::nullopt,
        .battery_percent = has_percent ? std::optional(values.battery_percent) : std::nullopt,
        .loss = bluetooth_loss_.text(),
        .repeats_itself = thermometer.repeats_itself(),
    };
    target.bluetooth_scan = {.running = bluetooth_.is_searching(), .found = bluetooth_.found()};
}

std::optional<network::NextPointReadings> UnitSide::read_next_point() {
    const schedule::NextPoint& next = plan_.next_point();
    if (next.state != schedule::NextPoint::State::Known) {
        return std::nullopt;
    }
    return network::NextPointReadings{
        .time = TimeService::text(next_point_time_, next.point.unix_s),
        .setpoint_c = next.point.value_c,
    };
}

void UnitSide::note_chip_asked() {
    room_.forget_chip_status();
}

std::optional<network::ChipReadings> UnitSide::read_chip() const {
    const std::optional<link::ChipStatus>& status = room_.chip_status();
    if (!status.has_value()) {
        return std::nullopt;
    }
    return network::ChipReadings{
        .cpu_version = status->cpu_version,
        .program_version = status->program_version,
        .board_revision = status->board_revision,
        .raw_uptime = status->uptime,
    };
}

void UnitSide::read(network::Readings& target) {
    const BoilerState boiler = boiler_.state();
    // The time after the state: an answer from later than now would count as very old.
    const std::uint32_t now = board::now_ms();
    const control::SensorSettings chosen = control_settings(settings_.values()).sensors;
    target.firmware_version = std::data(esp_app_get_description()->version);
    target.uptime_s = board::uptime_s();
    target.restart_reason = restart_reason::text();
    target.reduced_start = {.active = update_.is_reduced(), .minutes_left = update_.reduced_minutes_left()};
    target.local_time = TimeService::text(local_time_);
    target.storage_works = settings_.is_stored();
    target.not_stored = plan_.not_stored();
    target.own_settings = {.can_be_stored = settings_.ours_are_stored(), .back_in_use = still_back_in_use()};
    target.memory = read_memory();
    target.room_sensor = read_room_sensor(sensors_, bluetooth_, chosen.room_source, now);
    target.outside = read_outside(sensors_, chosen.outside_source, now);
    if (const schedule::Hold* const hold = plan_.hold()) {
        target.hold = read_hold(*hold);
    }
    target.next_point = read_next_point();
    read_bluetooth(target);
    error_statistics_.emplace(boiler.statistics);
    abilities_ = boiler.abilities;
    target.integral = boiler.integral_c;
    target.pid_floor_c = read_pid_floor(boiler, settings_.values());
    target.hybrid = read_hybrid(boiler, abilities_);
    target.burner_protection = &reserved::shown_burner_report();  // written by the main loop only, as this answer is
    target.boiler = {
        .model = boiler.model,
        .is_lost = is_boiler_lost(boiler, now),
        .connection = shown_connection(boiler, now),
        .cooling_requested = boiler.requests.cooling,
        .flow_target_c = boiler.flow_target_c,
        .remote_target_c = boiler.remote.active_c,
        .remote_function = boiler.remote.function,
        .error_statistics = error_statistics_->text(),
    };
    target.chip = read_chip();
    target.chip_restarts = chip_restart_.readings();
    target.mqtt = read_mqtt();
}

void UnitSide::reset(network::Reset what) {
    switch (what) {
        case network::Reset::Everything:
            screen_.reset(screen::ResetKind::Everything);
            break;
        case network::Reset::Wifi:
            screen_.reset(screen::ResetKind::Wifi);
            break;
        case network::Reset::Settings:
            screen_.reset(screen::ResetKind::Settings);
            break;
    }
}

}  // namespace ot3::app
