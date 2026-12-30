#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "control_vectors.h"
#include "json.h"
#include "ot3/boiler_side.h"
#include "ot3/settings_pass.h"

namespace ot3::test {

/// The built-in sensor of the vectors: answers normally with a raw value, or not at all. As the real one, it measures
/// when it is told to start; reading fetches that value later.
class BuiltinStandIn final : public control::BuiltinSensorPort {
public:
    [[nodiscard]] bool initialise() override { return raw.has_value(); }
    [[nodiscard]] bool start_measurement() override {
        measured_ = raw.value_or(0);
        return raw.has_value();
    }
    [[nodiscard]] control::RawMeasurement read_measurement() override {
        if (!raw.has_value()) {
            return {};
        }
        return {.status = control::RawMeasurement::Status::Done, .temperature_raw = measured_};
    }

    std::optional<std::uint32_t> raw;  ///< nothing: absent or broken

private:
    std::uint32_t measured_ = 0;
};

/// Hybrid is spec 04. One sequence needs its frost protection: 35 degrees while the room is below 6 degrees.
class HybridStandIn final : public control::HybridPort {
public:
    [[nodiscard]] bool calibrating(std::uint32_t /*now_ms*/, bool /*link_lost*/) override { return false; }
    [[nodiscard]] bool calibration_active() const override { return false; }
    [[nodiscard]] float calibration_flow() const override { return 65.0F; }
    [[nodiscard]] hybrid::ModulationLimit modulation_limit(const hybrid::ModulationLimit& wanted) override {
        return wanted;
    }
    [[nodiscard]] float flow_setpoint(const control::HybridRequest& request) override {
        return !request.heating_enabled && request.room_c < 6.0F ? 35.0F : kIdleFlowC;
    }
    [[nodiscard]] bool uses_outside() const override { return false; }
    [[nodiscard]] bool heating_limited() const override { return false; }
    [[nodiscard]] float trim() const override { return 0.0F; }
    void restore_trim(float /*trim_k*/) override {}
};

/// The settings pass and the whole boiler side, driven by the events of the vector files as 01-loop.json describes
/// them. The words that the link sends in between go nowhere.
class Bench {
public:
    Bench(const Deviations& deviations, std::uint32_t clock_ms);

    /// Advances the clock, applies the events, then does one settings pass and one control step.
    void pass(const json::Value& events, std::uint32_t default_dt_ms = 1000);
    void apply(const json::Value& events);
    void settings_pass();
    void control_step();
    void answer(link::MessageType type, std::uint8_t data_id, std::uint16_t data);
    /// Compares the 13 columns that loop, scenarios and long runs share, starting at `first_column` of the row.
    void compare(const json::Value& row, std::size_t first_column, Comparison& comparison);

    [[nodiscard]] const control::Controller& controller() const { return boiler.controller(); }
    [[nodiscard]] Requests requests() const { return boiler.granted_requests(clock_ms, hybrid); }
    [[nodiscard]] unsigned status() const { return link::status_byte(requests()); }
    /// Time to the next pass of the task if no answer is pending (spec 02, 4.5), as the vectors have it.
    [[nodiscard]] std::uint32_t wait_ms() const;

    std::uint32_t clock_ms;
    control::ControlSettings settings;
    bool settings_changed = false;
    control::SettingsPass sensors;
    BoilerSide boiler;
    BuiltinStandIn builtin;
    HybridStandIn hybrid;

private:
    void apply_setting(const std::string& name, const json::Value& value);
};

control::HeatingMode mode_from_name(const std::string& name);
std::uint32_t raw_from_temperature(double temperature_c);

/// The word for an ID that carries this value, in hexadecimal as in the vectors.
std::string word_with(std::uint8_t data_id, const link::RequestValues& values);
std::string hex_word(std::uint32_t word);

}  // namespace ot3::test
