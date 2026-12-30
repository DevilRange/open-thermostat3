#pragma once

#include <memory>
#include <optional>
#include <vector>

#include "../support/thermostat_core.h"
#include "fixes.h"
#include "hybrid_in_core.h"
#include "thermostat_port.h"

namespace ot3::sim {

/// The built-in sensor as its driver shows it: silent, or with the raw value of a temperature.
class SimulatedBuiltin final : public control::BuiltinSensorPort {
public:
    void set(std::optional<float> value_c) { value_c_ = value_c; }

    [[nodiscard]] bool initialise() override { return value_c_.has_value(); }
    [[nodiscard]] bool start_measurement() override { return value_c_.has_value(); }
    [[nodiscard]] control::RawMeasurement read_measurement() override;

private:
    std::optional<float> value_c_;
};

/// The real core behind the interface of the simulated house. It plays flash, RTC memory and MQTT broker, and the
/// Bluetooth receiver, which is not in core/ yet.
class CoreThermostat final : public Thermostat {
public:
    explicit CoreThermostat(const Fixes& fixes) : fixes_(fixes), hybrid_(fixes.hybrid) {}

    void start(StartReason reason, const StepInput& first) override;
    void step(const StepInput& input, std::vector<std::uint8_t>& to_stm32) override;
    [[nodiscard]] ThermostatState state() const override;

private:
    /// What has come during a slow pass of the main loop. A pass handles it at its end, but reads the UART only at its
    /// begin, so those bytes wait for the next one.
    struct Waiting {
        std::optional<float> pushed_room_c;
        std::optional<float> pushed_outside_c;
        std::optional<float> weather_c;
        std::uint32_t pushed_room_ms = 0;
        std::uint32_t pushed_outside_ms = 0;
        std::uint32_t weather_ms = 0;
        bool settings_changed = false;
        std::vector<std::uint8_t> from_stm32;
    };

    void collect(const StepInput& input);
    [[nodiscard]] test::CoreInput core_input(const StepInput& input);
    [[nodiscard]] control::SensorReading bluetooth(const StepInput& input);

    Fixes fixes_;
    SimulatedBuiltin builtin_;
    HybridInCore hybrid_;
    std::unique_ptr<test::ThermostatCore> core_;
    Waiting waiting_;
    std::uint32_t now_ms_ = 0;
    std::uint32_t ble_ms_ = 0;  // of the last packet, or of the start
    std::optional<float> ble_c_;
    bool ble_late_ = false;  // nothing came in time; stays until the next packet, also over a wrap of the counter
};

}  // namespace ot3::sim
