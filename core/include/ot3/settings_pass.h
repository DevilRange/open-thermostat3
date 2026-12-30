#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "ot3/builtin_sensor.h"
#include "ot3/control_settings.h"
#include "ot3/deviations.h"
#include "ot3/external_sensor.h"
#include "ot3/orders.h"
#include "ot3/outside_temperature.h"
#include "ot3/pushed_temperature.h"
#include "ot3/sensor_fallback.h"

namespace ot3::control {

/// Values of sources that keep their own rules elsewhere.
struct SourceReadings {
    SensorReading ble;         ///< spec 05b, section 7
    BoilerOutside boiler;      ///< spec 02
    bool early_start = false;  ///< schedule::RoomSchedule::starts_early(), for burner protection (F05)
};

/// The settings pass of spec 01, 4.1: polls the sensors, chooses room and outside temperature and applies mode and
/// settings. It belongs to the main loop. The sensor objects belong to the same task; other tasks send their values as
/// messages.
class SettingsPass {
public:
    explicit SettingsPass(const Deviations& deviations);

    /// `settings_changed`: any setting of the thermostat has changed since the last call, or the hourly record of
    /// BoilerSide.
    const Orders& run(std::uint32_t now_ms, const ControlSettings& settings, bool settings_changed,
                      const SourceReadings& readings, BuiltinSensorPort& builtin_port);

    [[nodiscard]] const Orders& orders() const { return orders_; }
    [[nodiscard]] ExternalSensor& external() { return external_; }
    [[nodiscard]] PushedTemperature& pushed_room() { return pushed_room_; }
    [[nodiscard]] PushedTemperature& pushed_outside() { return pushed_outside_; }
    [[nodiscard]] WeatherReport& diyless_weather() { return diyless_weather_; }
    [[nodiscard]] WeatherReport& weather_api() { return weather_api_; }
    [[nodiscard]] WeatherReport& open_weather_map() { return open_weather_map_; }
    [[nodiscard]] const BuiltinSensor& builtin() const { return builtin_; }
    /// By how much the chosen room sensor differs from the built-in one; to be kept over a restart (F01).
    [[nodiscard]] SensorDifference& sensor_difference() { return fallback_.difference(); }

private:
    void apply_sensor_settings(const SensorSettings& sensors);
    void choose_room_sensor(const RoomSensor& sensor);
    void apply_offsets(const SensorSettings& sensors);
    void update_sources(std::uint32_t now_ms, BuiltinSensorPort& builtin_port);
    [[nodiscard]] bool builtin_is_read() const;
    /// The value of the built-in sensor, with its offset whatever the room source is. Nothing without a good one.
    [[nodiscard]] std::optional<float> reported_builtin() const;
    void update_room(std::uint32_t now_ms, const SensorReading& ble);
    [[nodiscard]] SensorReading chosen_reading(std::uint32_t now_ms, const SensorReading& ble) const;
    [[nodiscard]] SensorReading room_reading(std::uint32_t now_ms, const SensorReading& ble);
    void choose_outside(std::uint32_t now_ms, const SensorSettings& sensors, const SourceReadings& readings);

    Deviations deviations_;
    BuiltinSensor builtin_;
    ExternalSensor external_;
    PushedTemperature pushed_room_;
    PushedTemperature pushed_outside_;
    WeatherReport diyless_weather_;
    WeatherReport weather_api_;
    WeatherReport open_weather_map_;
    OutsideBridge outside_bridge_;
    SensorFallback fallback_;
    Orders orders_;
    RoomSensor room_sensor_;
    float builtin_offset_k_ = 0.0F;  // the setting, for the time in which another sensor is the source
    bool falls_back_ = false;        // the setting, or because of the next one
    bool is_left_out_ = false;       // the chosen room sensor, in this start
    bool first_pass_ = true;
};

}  // namespace ot3::control
