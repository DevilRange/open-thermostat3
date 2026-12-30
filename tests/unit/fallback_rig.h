#pragma once

#include <cmath>
#include <cstdint>

#include "control_rig.h"

namespace ot3::test {

/// Bluetooth is chosen; the built-in sensor measures 23.0, the thermometer 21.0.
struct FallbackRig : ControlRig {
    explicit FallbackRig(bool enabled = true, const Deviations& deviations = {}, std::uint32_t start_ms = 5000)
        : ControlRig(deviations, start_ms) {
        settings.heating.mode = control::HeatingMode::Heat;
        settings.heating.room_setpoint_c = 22.0F;
        settings.sensors.room_source = control::RoomSource::Ble;
        settings.sensors.fallback_to_builtin = enabled;
        builtin.temperature_c = 23.0;
        chosen_is_good();
    }
    void chosen_is_good(float value_c = 21.0F) { readings.ble = {.ready = true, .good = true, .value_c = value_c}; }
    void chosen_fails() { readings.ble.good = false; }
    void minutes(int count) { passes(count * 60); }
    /// Until the difference of -2 K is known.
    void learn() { minutes(6 * 60 + 1); }
    void change(void (*what)(control::ControlSettings&)) {
        what(settings);
        change_settings();
    }

    [[nodiscard]] bool active() const { return sensors.orders().room_fallback.active; }
    [[nodiscard]] float used_c() const { return room().raw_c; }
};

inline bool is_near(float value, double expected) {
    return std::fabs(static_cast<double>(value) - expected) < 0.01;
}

}  // namespace ot3::test
