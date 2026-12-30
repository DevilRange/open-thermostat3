// What the unit has for the broker of the smart home (specs/03d), and what the web page shows of it.
#include <algorithm>

#include "ot3/board/time.h"
#include "ot3/elapsed.h"
#include "reserved_memory.h"
#include "settings_mapping.h"
#include "unit_side.h"

namespace ot3::app {
namespace {

using Age = std::optional<std::uint32_t>;  ///< in milliseconds
using Seconds = std::optional<std::uint32_t>;

mqtt::SourceReport report(bool selected, bool connected, float temperature_c) {
    return {
        .selected = selected,
        .connected = connected,
        .temperature_c = connected ? temperature_c : mqtt::kNoTemperature,
        .last_seen_s = {},
    };
}

Seconds seconds_of(const Age& age_ms) {
    constexpr std::uint32_t kMillisecondsPerSecond = 1000;
    return age_ms.has_value() ? Seconds(*age_ms / kMillisecondsPerSecond) : std::nullopt;
}

mqtt::SourceReport with_age(mqtt::SourceReport source, const Age& age_ms) {
    source.last_seen_s = seconds_of(age_ms);
    return source;
}

mqtt::SourceReport report(bool selected, const control::SensorReading& reading, const Age& age_ms) {
    return with_age(report(selected, reading.good, reading.value_c), age_ms);
}

mqtt::SourceReport report(bool selected, const control::PushedTemperature& pushed) {
    const std::uint32_t now_ms = board::now_ms();
    return report(selected, pushed.reading(now_ms), pushed.age_ms(now_ms));
}

mqtt::SourceReport report(bool selected, const control::WeatherReport& weather) {
    const control::OutsideValue value = weather.value(false);
    return with_age(report(selected, value.valid, value.value_c), weather.age_ms(board::now_ms()));
}

std::optional<float> value_of(const control::SensorReading& reading) {
    return reading.good ? std::optional(reading.value_c) : std::nullopt;
}

mqtt::HoldReport report(const schedule::Hold* hold) {
    if (hold == nullptr) {
        return {.mode = schedule::HoldMode::Off, .temperature_c = 0.0F, .until_s = 0};
    }
    return {.mode = hold->mode(), .temperature_c = hold->temperature_c(), .until_s = hold->until_s()};
}

mqtt::BluetoothReport report(const BluetoothPart& bluetooth) {
    const std::uint32_t now_ms = board::now_ms();
    const sensors::BleThermometer& thermometer = bluetooth.thermometer();
    const sensors::ThermometerValues& values = thermometer.values();
    return {
        .connected = thermometer.is_good(now_ms),
        .battery_mv = values.tells_battery_mv ? std::optional(values.battery_mv) : std::nullopt,
        .battery_percent = values.tells_battery_percent ? std::optional(values.battery_percent) : std::nullopt,
        .humidity_percent = values.humidity_percent,
        .temperature_c = values.temperature_c,
        .packet_loss_percent = static_cast<std::uint8_t>(thermometer.statistics().loss_percent()),
        .rssi_dbm = thermometer.rssi_dbm(),
        .last_seen_s = seconds_of(bluetooth.age_ms(now_ms)),
    };
}

mqtt::DisplayReport report(const display::Display::State& state, std::uint16_t ambient_light) {
    return {
        .level = state.brightness,
        .lit = state.light != display::Light::Off,
        .dimmed = state.light == display::Light::Dimmed,
        .ambient_light = ambient_light,
    };
}

std::optional<std::int64_t> clock_s() {
    return TimeService::now().valid ? std::optional<std::int64_t>(TimeService::unix_time_s()) : std::nullopt;
}

}  // namespace

network::MqttReadings UnitSide::read_mqtt() {
    const network::Status& status = network_.status();
    sensor_topics_.emplace(network::sensor_topics(settings_.values().get<settings::Id::MqttIdTopics>()));
    return {
        .in_use = status.mqtt_in_use,
        .connected = status.mqtt_connected,
        .error = status.mqtt_error,
        .room_topic = sensor_topics_->room.view(),
        .outside_topic = sensor_topics_->outside.view(),
    };
}

/// All fields in one piece, so that none can be forgotten.
void UnitSide::read(mqtt::LiveValues& target) {
    using Room = control::RoomSource;
    using Outside = control::OutsideSource;
    const control::Orders& orders = sensors_.orders();
    const BoilerState& boiler = boiler_.state();
    const control::SensorSettings chosen = control_settings(settings_.values()).sensors;
    const Room room = chosen.room_source;
    const Outside outside = chosen.outside_source;
    const control::SensorReading wired = sensors_.external().reading();
    // The wired sensor is one for both purposes.
    const bool wired_is_chosen = room == Room::External || outside == Outside::External;
    const control::BurnerReport& burner = reserved::shown_burner_report();
    target = {
        .room = orders.room,
        .room_filtered_c = boiler.room_filtered_c,
        .outside_c = orders.outside_c,
        .flow_setpoint_c = boiler.flow_target_c,
        .boiler = boiler.model,
        .boiler_lost = is_boiler_lost(boiler, board::now_ms()),
        .cooling_requested = boiler.requests.cooling,
        .integral = boiler.integral_restored ? std::optional(boiler.integral_c) : std::nullopt,
        .integral_restored = boiler.integral_restored,
        .wired_c = value_of(wired),
        .builtin_c = orders.builtin_c,
        .bluetooth = room == Room::Ble ? std::optional(report(bluetooth_)) : std::nullopt,
        .pushed_room = report(room == Room::Pushed, sensors_.pushed_room()),
        .builtin = report(room == Room::Builtin, orders.builtin_c.has_value(), orders.builtin_c.value_or(0.0F)),
        .wired = report(wired_is_chosen, wired, sensors_.external().age_ms(board::now_ms())),
        .pushed_outside = report(outside == Outside::Pushed, sensors_.pushed_outside()),
        .diyless = report(outside == Outside::Diyless, sensors_.diyless_weather()),
        .open_weather_map = report(outside == Outside::OpenWeatherMap, sensors_.open_weather_map()),
        .weather_api = report(outside == Outside::WeatherApi, sensors_.weather_api()),
        .hold = report(plan_.hold()),
        .curve_outside = orders.curve_outside.origin,
        .room_fallback = orders.room_fallback.active,
        .burner = burner,
        .burner_times = burner_clock_.tell(burner, clock_s()),
        .burner_was_announced = burner_mark(),
        .display = report(display_.state(), room_.light().value_or(0)),
        .uptime_s = board::uptime_s(),
        .wifi_rssi_dbm = {},  // the network fills it in
    };
}

/// Whether the broker may have the sensors of burner protection, as it stands in the flash. The client asks for this
/// only with a connection, so now is the time to store it: the sensors go out as soon as it says yes.
bool UnitSide::burner_mark() {
    if (!burner_mark_.has_value()) {
        burner_mark_ = settings_.burner_was_announced();
        wanted_burner_mark_ = *burner_mark_;
    }
    if (mqtt::tells_burner_protection(settings_.values())) {
        wanted_burner_mark_ = true;
    }
    return *burner_mark_;
}

void UnitSide::burner_sensors_are_gone() {
    if (!mqtt::tells_burner_protection(settings_.values())) {
        wanted_burner_mark_ = false;
    }
}

void UnitSide::save_burner_mark(std::uint32_t now_ms) {
    constexpr std::uint32_t kRetryMs = 600'000;  // every try that fails is a line in the log
    if (!burner_mark_.has_value() || *burner_mark_ == wanted_burner_mark_) {
        return;
    }
    if (burner_mark_tried_ms_.has_value() && !has_elapsed(now_ms, *burner_mark_tried_ms_, kRetryMs)) {
        return;
    }
    settings_.note_burner_announced(wanted_burner_mark_);
    burner_mark_ = settings_.burner_was_announced();
    const bool has_failed = *burner_mark_ != wanted_burner_mark_;
    burner_mark_tried_ms_ = has_failed ? std::optional(now_ms) : std::nullopt;
}

void UnitSide::take_integral_message(std::string_view text) {
    boiler_.hand_over_integral_message(text);
}

std::string_view UnitSide::integral_to_send(std::span<char> buffer) {
    const std::optional<control::IntegralText> due = boiler_.take_integral_to_publish();
    if (!due || due->view().size() > buffer.size()) {
        return {};
    }
    const std::string_view text = due->view();
    std::ranges::copy(text, buffer.begin());
    return {buffer.data(), text.size()};
}

std::span<const link::TrafficEntry> UnitSide::traffic_log() {
    return boiler_.traffic_log().waiting();
}

void UnitSide::drop_traffic_log(std::size_t entries) {
    boiler_.traffic_log().drop(entries);
}

void UnitSide::work() {
    desk_.work();
    boiler_.traffic_log().collect(mqtt::collects_log(settings_.values().get<settings::Id::OtMqttOut>()));
}

}  // namespace ot3::app
