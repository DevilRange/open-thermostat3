#include "core_adapter.h"

#include <cmath>
#include <limits>
#include <utility>

#include "ot3/elapsed.h"

namespace ot3::sim {

namespace {

constexpr std::uint32_t kBleLimitMs = 180'000;  // three times the interval of 60 s (spec 05b, section 4)
constexpr std::uint32_t kMillisecondsPerSecond = 1000;

control::HeatingSettings heating_settings(const UserSettings& user) {
    return {.mode = static_cast<control::HeatingMode>(user.mode),
            .algorithm = static_cast<control::Algorithm>(user.algorithm),
            .room_setpoint_c = user.room_setpoint_c,
            .pid = {.kp = user.kp, .ki = user.ki},
            .band = {.top_k = user.band_top_k,
                     .bottom_k = user.band_bottom_k,
                     .curve_offset_c = user.curve_offset_c,
                     .curve_slope = user.curve_slope},
            .ch_min_c = user.ch_min_c,
            .ch_max_c = user.ch_max_c,
            .pid_floor_c = user.pid_floor_c,
            .manual_setpoint_c = user.manual_setpoint_c,
            .heat_on_sensor_failure = user.heat_on_sensor_failure,
            .sensor_failure_setpoint_c = user.sensor_failure_setpoint_c,
            .room_filter_factor = user.room_filter_factor,
            .burner_protection = {.level = user.burner_protection}};
}

control::ControlSettings core_settings(const UserSettings& user) {
    control::ControlSettings settings;
    settings.heating = heating_settings(user);
    settings.sensors.room_source = static_cast<control::RoomSource>(user.room_source);
    settings.sensors.outside_source = static_cast<control::OutsideSource>(user.outside_source);
    settings.sensors.fallback_to_builtin = user.sensor_fallback;
    settings.hot_water = {.enabled = user.hot_water,
                          .setpoint_c = user.hot_water_setpoint_c,
                          .legionella_boost = user.legionella_boost,
                          .legionella_weekday = user.legionella_weekday};
    return settings;
}

}  // namespace

control::RawMeasurement SimulatedBuiltin::read_measurement() {
    using Status = control::RawMeasurement::Status;
    if (!value_c_) {
        return {.status = Status::Failed, .temperature_raw = 0};
    }
    constexpr double kLowestC = -50.0;  // data sheet of the AHT20: 200 K over 20 bits, starting at -50 C
    constexpr double kStepsPerK = 1048576.0 / 200.0;
    const double steps = (static_cast<double>(*value_c_) - kLowestC) * kStepsPerK;
    return {.status = Status::Done, .temperature_raw = static_cast<std::uint32_t>(std::lround(steps))};
}

void CoreThermostat::start(StartReason reason, const StepInput& first) {
    test::Kept kept = core_ ? core_->kept() : test::Kept{};
    if (reason == StartReason::PowerOn) {
        kept.rtc_integral = 0.0F;
    }
    hybrid_.restart();
    core_ = std::make_unique<test::ThermostatCore>(fixes_.core, kept, first.now_ms, builtin_, hybrid_);
    now_ms_ = first.now_ms;
    ble_ms_ = first.now_ms;
    ble_c_.reset();
    ble_late_ = false;
    waiting_ = {};
}

void CoreThermostat::collect(const StepInput& input) {
    const auto take = [&input](const std::optional<float>& from, std::int32_t moment_ms, std::optional<float>& to,
                               std::uint32_t& to_ms) {
        if (from) {
            to = from;
            to_ms = input.now_ms + static_cast<std::uint32_t>(moment_ms);
        }
    };
    const Moments& moments = input.moments;
    take(input.pushed_room_c, moments.pushed_room_ms, waiting_.pushed_room_c, waiting_.pushed_room_ms);
    take(input.pushed_outside_c, moments.pushed_outside_ms, waiting_.pushed_outside_c, waiting_.pushed_outside_ms);
    take(input.weather_c, moments.weather_ms, waiting_.weather_c, waiting_.weather_ms);
    waiting_.settings_changed = waiting_.settings_changed || input.settings_changed;
    waiting_.from_stm32.insert(waiting_.from_stm32.end(), input.from_stm32.begin(), input.from_stm32.end());
}

test::CoreInput CoreThermostat::core_input(const StepInput& input) {
    const auto after_now = [&input](std::uint32_t moment_ms) {
        return static_cast<std::int32_t>(moment_ms - input.now_ms);
    };
    const WallClock& clock = input.clock;
    // Without a network time the device counts from 1970.
    const std::int64_t unix_s = clock.valid ? clock.unix_s : std::int64_t{input.now_ms / kMillisecondsPerSecond};
    const Moments& moments = input.moments;
    const bool pass_was_slow = moments.pass_ms != 0;
    return {
        .now_ms = input.now_ms,
        .network = input.network,
        .unix_time_s = static_cast<std::uint32_t>(unix_s),
        .time = {.valid = clock.valid, .weekday = clock.weekday, .hour = clock.hour, .day_of_year = clock.day_of_year},
        .settings = core_settings(input.settings),
        .settings_changed = waiting_.settings_changed,
        .ble = bluetooth(input),
        .pushed_room_c = waiting_.pushed_room_c,
        .pushed_outside_c = waiting_.pushed_outside_c,
        .weather_c = waiting_.weather_c,
        .from_stm32 = pass_was_slow ? std::span<const std::uint8_t>{} : waiting_.from_stm32,
        .moments = {.pass_ms = moments.pass_ms,
                    .pushed_room_ms = after_now(waiting_.pushed_room_ms),
                    .pushed_outside_ms = after_now(waiting_.pushed_outside_ms),
                    .weather_ms = after_now(waiting_.weather_ms),
                    .boiler_task_ms = moments.boiler_task_ms,
                    .boiler_task_first = moments.boiler_task_first},
        .main_loop_is_busy = moments.main_loop_is_busy};
}

control::SensorReading CoreThermostat::bluetooth(const StepInput& input) {
    if (input.ble_c) {
        ble_c_ = input.ble_c;
        ble_ms_ = input.now_ms;
        ble_late_ = false;
    }
    ble_late_ = ble_late_ || has_elapsed(input.now_ms, ble_ms_, kBleLimitMs);
    return {.ready = ble_c_.has_value() || ble_late_,
            .good = ble_c_.has_value() && !ble_late_,
            .value_c = ble_c_.value_or(0.0F)};
}

void CoreThermostat::step(const StepInput& input, std::vector<std::uint8_t>& to_stm32) {
    now_ms_ = input.now_ms;
    builtin_.set(input.builtin_c);
    hybrid_.prepare(core_->boiler(),
                    input.clock.valid ? static_cast<std::int8_t>(input.clock.hour) : hybrid::kHourUnknown,
                    input.now_ms + static_cast<std::uint32_t>(input.moments.boiler_task_ms));
    collect(input);
    core_->step(core_input(input), to_stm32);
    if (!input.moments.main_loop_is_busy) {
        std::vector<std::uint8_t> bytes = std::exchange(waiting_, {}).from_stm32;
        if (input.moments.pass_ms != 0) {
            waiting_.from_stm32 = std::move(bytes);
        }
    }
}

ThermostatState CoreThermostat::state() const {
    constexpr float kNone = std::numeric_limits<float>::quiet_NaN();
    const control::Controller& control = core_->boiler().controller();
    const control::Orders& orders = core_->room().sensors().orders();
    const hybrid::Result& hybrid = hybrid_.result();
    const Requests requests = core_->requests(now_ms_);
    return {.flow_setpoint_c = control.flow_setpoint(),
            .heating = requests.heating,
            .hot_water = requests.hot_water,
            .cooling = requests.cooling,
            .room_c = control.room().known() ? control.room().value() : kNone,
            .outside_c = orders.outside_c,
            .integral_c = control.pid().integral(),
            .hybrid = hybrid_.memory(),
            .hybrid_phase = hybrid_.phase(),
            .room_failed = orders.room.failed,
            .on_builtin = orders.room_fallback.active,
            .link_lost = core_->boiler().link().presence.is_lost(now_ms_),
            .locked_out = hybrid.decision.state == hybrid::State::OffLock,
            .window_open = hybrid.window_open,
            .held_back = control.burner_protection().is_held_back};
}

}  // namespace ot3::sim
