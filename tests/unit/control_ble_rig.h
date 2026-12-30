#pragma once

#include <doctest/doctest.h>

#include <cstdint>
#include <string_view>
#include <vector>

#include "control_rig.h"
#include "sensors_ble_bench.h"

/// The Bluetooth thermometer together with the control, for unit tests.
namespace ot3::control::test {

using ot3::sensors::BleAddress;
using ot3::sensors::BleThermometer;
using ot3::sensors::usable_address;
using ot3::sensors::test::kAddress;
using ot3::sensors::test::kConfigured;
using ot3::test::ControlRig;

inline constexpr float kFailureFlowC = 47.0F;

/// The main loop of the thermostat, as far as the Bluetooth thermometer is concerned: once a second. The target is
/// 22.0, the built-in sensor measures 23.0.
struct BleRig : ControlRig {
    explicit BleRig(RoomSource source, std::string_view stored_address, std::uint32_t start_ms = 5000)
        : ControlRig({}, start_ms) {
        settings.heating.mode = HeatingMode::Heat;
        settings.heating.room_setpoint_c = 22.0F;
        settings.heating.heat_on_sensor_failure = true;
        settings.heating.sensor_failure_setpoint_c = kFailureFlowC;
        builtin.temperature_c = 23.0;
        choose(source, stored_address);
    }

    /// As the screen stores it; acts in the next step.
    void choose(RoomSource source, std::string_view new_address) {
        address = new_address;
        settings.sensors.room_source = source;
        settings.sensors.ble_address = usable_address(new_address);
        change_settings();
    }
    void step(std::uint32_t step_ms = 1000) {
        const std::uint32_t then_ms = now_ms + step_ms;
        (void)thermometer.set_address(then_ms, address);
        thermometer.set_enabled(then_ms, settings.sensors.room_source == RoomSource::Ble);
        thermometer.update(then_ms);
        readings.ble = {.ready = thermometer.is_ready(),
                        .good = thermometer.is_good(then_ms),
                        .value_c = thermometer.values().temperature_c};
        pass(step_ms);
    }
    void steps(int count) {
        for (int i = 0; i < count; ++i) {
            step();
        }
    }
    /// A packet in the custom format with this temperature, taken before the next step.
    void send(const BleAddress& sender, std::int16_t hundredths_c) {
        std::vector<std::uint8_t> data = ot3::sensors::test::custom_packet(++counter);
        data[10] = static_cast<std::uint8_t>(hundredths_c & 0xFF);
        data[11] = static_cast<std::uint8_t>(hundredths_c >> 8);
        (void)thermometer.receive(now_ms, {.sender = sender, .data = data});
    }
    /// Heats with 20.0 from a pushed value or from the first thermometer.
    void heat_with_20() {
        for (int i = 0; i < 30; ++i) {
            push_room(20.0F);
            send(kAddress, 2000);
            step();
        }
        REQUIRE(room().raw_c == 20.0F);
        REQUIRE(room().ready);
        REQUIRE(requests().heating);
    }

    [[nodiscard]] bool active() const { return sensors.orders().room_fallback.active; }
    /// Heats with the fixed setpoint for a failed sensor, not by any room temperature.
    [[nodiscard]] bool heats_without_sensor() const {
        return room().failed && requests().heating && controller.flow_setpoint() == kFailureFlowC;
    }

    BleThermometer thermometer{{}};
    std::string_view address;
    std::uint8_t counter = 0;
};

}  // namespace ot3::control::test
