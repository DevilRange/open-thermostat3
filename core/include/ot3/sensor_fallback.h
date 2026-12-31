#pragma once

#include <cstdint>

#include "ot3/control_settings.h"
#include "ot3/sensor_difference.h"
#include "ot3/sensor_rules.h"

namespace ot3::control {

/// For page, screen and MQTT.
struct FallbackState {
    bool active = false;        ///< the built-in sensor stands in for the chosen one
    bool is_corrected = false;  ///< by the learned difference, which may become known only meanwhile
    std::uint32_t minutes = 0;  ///< so long already
};

/// F01, docs/features/F01-sensor-fallback.md: the built-in sensor stands in for a room sensor that has failed. When a
/// sensor has failed is not decided here, but by the sensor itself (spec 01, 8.4). The difference between the two is
/// learned also while the setting is off, so that switching it on later starts with a corrected value.
class SensorFallback {
public:
    struct Input {
        bool enabled = false;          ///< setting `sensorFallback`
        RoomSensor sensor;             ///< the chosen one
        SensorReading chosen;          ///< its value
        SensorReading builtin;         ///< without any offset
        float manual_offset_k = 0.0F;  ///< for the built-in sensor, as long as no difference is learned
    };

    /// One settings pass. Returns what the room temperature is taken from.
    [[nodiscard]] SensorReading step(std::uint32_t now_ms, const Input& input);

    /// There is no chosen sensor that could fail.
    void stop() { state_ = {}; }

    [[nodiscard]] const FallbackState& state() const { return state_; }
    [[nodiscard]] SensorDifference& difference() { return difference_; }

private:
    void follow(const RoomSensor& sensor);
    [[nodiscard]] bool chosen_is_back(std::uint32_t now_ms, bool is_good);
    void learn(std::uint32_t now_ms, const Input& input);
    void count_minutes(std::uint32_t now_ms);

    SensorDifference difference_;
    FallbackState state_;
    RoomSensor sensor_;
    std::uint32_t minute_ms_ = 0;      // start of the present minute of the state
    std::uint32_t good_since_ms_ = 0;  // the chosen sensor, if `was_good_`
    bool was_good_ = false;
    bool is_on_trial_ = false;  // the chosen sensor had failed and is not back yet
};

}  // namespace ot3::control
