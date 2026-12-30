#include "ot3/settings_pass.h"

#include <cmath>

#include "ot3/fallback_limits.h"

namespace ot3::control {

SettingsPass::SettingsPass(const Deviations& deviations)
    : deviations_(deviations),
      builtin_(deviations),
      external_(deviations),
      pushed_room_(deviations),
      pushed_outside_(deviations),
      diyless_weather_(fallback::kDiylessWeatherLimitMs),
      weather_api_(fallback::kWeatherServiceLimitMs),
      open_weather_map_(fallback::kWeatherServiceLimitMs),
      outside_bridge_(deviations) {}

const Orders& SettingsPass::run(std::uint32_t now_ms, const ControlSettings& settings, bool settings_changed,
                                const SourceReadings& readings, BuiltinSensorPort& builtin_port) {
    const bool take_over = settings_changed || first_pass_;
    first_pass_ = false;
    if (take_over) {
        apply_sensor_settings(settings.sensors);
    }
    update_sources(now_ms, builtin_port);
    orders_.builtin_c = reported_builtin();

    const bool was_failed = orders_.room.failed;
    update_room(now_ms, readings.ble);
    choose_outside(now_ms, settings.sensors, readings);
    orders_.early_start = readings.early_start;

    if (take_over || orders_.room.failed != was_failed) {
        orders_.mode = decide_mode(orders_.mode, settings.heating, orders_.room.failed, deviations_);
        orders_.heating = settings.heating;
        orders_.hot_water = settings.hot_water;
        orders_.boiler = settings.boiler;
        ++orders_.revision;
    }
    return orders_;
}

void SettingsPass::apply_sensor_settings(const SensorSettings& sensors) {
    const bool was_read_for_others = builtin_is_read() && room_sensor_.source != RoomSource::Builtin;
    choose_room_sensor(room_sensor(sensors));
    pushed_room_.enable(room_sensor_.source == RoomSource::Pushed);
    pushed_outside_.enable(sensors.outside_source == OutsideSource::Pushed);
    external_.set_fault_rules({
        .largest_change_k = sensors.fault_change_threshold_k,
        .tolerated_count = sensors.fault_count_ignore,
    });
    apply_offsets(sensors);
    if (was_read_for_others && room_sensor_.source == RoomSource::Builtin) {
        builtin_.correct_present_value();
    }
    is_left_out_ = sensors.network_sources_left_out &&
                   (room_sensor_.source == RoomSource::Ble || room_sensor_.source == RoomSource::Pushed);
    falls_back_ = sensors.fallback_to_builtin || is_left_out_;
    // While the external sensor is chosen, the setting is the offset of that one.
    const bool is_of_external = room_sensor_.source == RoomSource::External;
    builtin_offset_k_ = is_of_external ? 0.0F : offset_from_steps(sensors.room_offset_steps).value_or(0.0F);
}

void SettingsPass::choose_room_sensor(const RoomSensor& sensor) {
    if (sensor == room_sensor_) {
        return;
    }
    room_sensor_ = sensor;
    ++orders_.room_sensor_changes;
    switch (sensor.source) {
        case RoomSource::Builtin:
            builtin_.chosen();
            break;
        case RoomSource::Pushed:
            pushed_room_.chosen();
            break;
        case RoomSource::External:
            external_.chosen();
            break;
        default:
            break;
    }
}

void SettingsPass::apply_offsets(const SensorSettings& sensors) {
    if (const auto offset_k = offset_from_steps(sensors.room_offset_steps)) {
        if (room_sensor_.source == RoomSource::Builtin) {
            builtin_.set_offset(*offset_k);
        } else if (room_sensor_.source == RoomSource::External) {
            external_.set_offset(*offset_k);
        }
    }
    // Second, because it wins if the external sensor serves both room and outside.
    if (const auto offset_k = offset_from_steps(sensors.outside_offset_steps);
        offset_k && sensors.outside_source == OutsideSource::External) {
        external_.set_offset(*offset_k);
    }
}

void SettingsPass::update_sources(std::uint32_t now_ms, BuiltinSensorPort& builtin_port) {
    builtin_.update(now_ms);
    if (builtin_is_read()) {
        builtin_.poll(now_ms, builtin_port);
    }
    external_.update(now_ms);
    pushed_room_.update(now_ms);
    pushed_outside_.update(now_ms);
    diyless_weather_.update(now_ms);
    weather_api_.update(now_ms);
    open_weather_map_.update(now_ms);
}

bool SettingsPass::builtin_is_read() const {
    return room_sensor_.source == RoomSource::Builtin || deviations_.builtin_always_read || falls_back_;
}

std::optional<float> SettingsPass::reported_builtin() const {
    const SensorReading reading = builtin_.reading();
    if (!builtin_is_read() || !reading.good) {
        return std::nullopt;
    }
    return room_sensor_.source == RoomSource::Builtin ? reading.value_c : builtin_.measured_c() + builtin_offset_k_;
}

void SettingsPass::update_room(std::uint32_t now_ms, const SensorReading& ble) {
    if (room_sensor_.source > RoomSource::External) {
        fallback_.stop();
        orders_.room_fallback = fallback_.state();
        return;  // no such source: nothing changes
    }
    orders_.room = next_room_state(orders_.room, room_reading(now_ms, ble));
}

SensorReading SettingsPass::room_reading(std::uint32_t now_ms, const SensorReading& ble) {
    SensorReading measured = builtin_.reading();
    measured.value_c = builtin_.measured_c();
    SensorReading chosen = chosen_reading(now_ms, ble);
    chosen.ready = chosen.ready || is_left_out_;  // failed, if it is not good
    SensorReading reading = fallback_.step(now_ms, {
                                                       .enabled = falls_back_,
                                                       .sensor = room_sensor_,
                                                       .chosen = chosen,
                                                       .builtin = measured,
                                                       .manual_offset_k = builtin_offset_k_,
                                                   });
    // A difference that becomes known during a fallback moves the value at once, as another sensor does.
    const FallbackState& now = fallback_.state();
    if (now.active != orders_.room_fallback.active || now.is_corrected != orders_.room_fallback.is_corrected) {
        ++orders_.room_sensor_changes;
    }
    orders_.room_fallback = now;
    if (is_left_out_ && !reading.good) {
        reading.ready = measured.ready;  // no failure before the built-in sensor has had its time for a first value
    }
    return reading;
}

SensorReading SettingsPass::chosen_reading(std::uint32_t now_ms, const SensorReading& ble) const {
    switch (room_sensor_.source) {
        case RoomSource::Builtin:
            return builtin_.reading();
        case RoomSource::Pushed:
            return pushed_room_.reading(now_ms);
        case RoomSource::External:
            return external_.reading();
        default:
            return ble;
    }
}

void SettingsPass::choose_outside(std::uint32_t now_ms, const SensorSettings& sensors, const SourceReadings& readings) {
    const SensorReading external_reading = external_.reading();
    const SensorReading pushed_reading = pushed_outside_.reading(now_ms);
    const OutsideReadings outside{
        .external = {.value_c = external_reading.value_c, .valid = external_reading.good},
        .boiler = readings.boiler,
        .pushed = {.value_c = pushed_reading.value_c, .valid = pushed_reading.good},
        .diyless = diyless_weather_.value(sensors.use_feels_like),
        .weather_api = weather_api_.value(sensors.use_feels_like),
        .open_weather_map = open_weather_map_.value(sensors.use_feels_like),
    };
    orders_.outside_c = select_outside(sensors, outside, deviations_);
    if (deviations_.outside_loss_bridged) {
        const bool cannot_answer = sensors.weather_is_incomplete && deviations_.weather_needs_key_and_position;
        outside_bridge_.leave_out_network(sensors.network_sources_left_out);
        outside_bridge_.update(now_ms, sensors.outside_source, orders_.outside_c, cannot_answer);
        orders_.curve_outside = outside_bridge_.curve();
        return;
    }
    orders_.curve_outside = {
        .value_c = orders_.outside_c,
        .origin = std::isnan(orders_.outside_c) ? CurveOutside::Origin::None : CurveOutside::Origin::Live,
    };
}

}  // namespace ot3::control
