#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>

#include "ot3/builtin_sensor.h"
#include "ot3/sensors_aht20.h"

namespace ot3::test {

/// The 7 bytes of a sensor that has measured this.
inline std::array<std::uint8_t, 7> result_of(std::uint32_t temperature_raw, std::uint32_t humidity_raw) {
    const auto byte = [](std::uint32_t bits) { return static_cast<std::uint8_t>(bits & 0xFFU); };
    std::array<std::uint8_t, 7> result = {
        0x1C,
        byte(humidity_raw >> 12U),
        byte(humidity_raw >> 4U),
        byte((humidity_raw << 4U) | (temperature_raw >> 16U)),
        byte(temperature_raw >> 8U),
        byte(temperature_raw),
        0,
    };
    result.back() = sensors::aht20_checksum(std::span(result).first(6));
    return result;
}

/// The built-in sensor of the vectors behind the bytes of its bus. As the real one, it measures when it is told to
/// start; reading fetches the result of the last start that it heard.
class BusStandIn final : public control::BuiltinSensorPort {
public:
    enum class Mode : std::uint8_t { Works, Silent, WrongChecksum };

    [[nodiscard]] bool initialise() override { return mode != Mode::Silent; }
    [[nodiscard]] bool start_measurement() override {
        ++starts;
        if (mode == Mode::Silent) {
            return false;
        }
        result_ = result_of(temperature_raw, humidity_raw);
        return true;
    }
    [[nodiscard]] control::RawMeasurement read_measurement() override {
        constexpr std::uint8_t kIdle = 0x1C;
        if (mode == Mode::Silent) {
            return sensors::aht20_is_busy(std::nullopt)
                       ? control::RawMeasurement{.status = control::RawMeasurement::Status::Busy}
                       : sensors::decode_aht20_result({});
        }
        if (sensors::aht20_is_busy(kIdle)) {
            return {.status = control::RawMeasurement::Status::Busy};
        }
        std::array<std::uint8_t, 7> result = result_;
        result.back() ^= mode == Mode::WrongChecksum ? 1U : 0U;
        return sensors::decode_aht20_result(result);
    }

    Mode mode = Mode::Works;
    std::uint32_t temperature_raw = 0;
    std::uint32_t humidity_raw = 0;
    std::uint32_t starts = 0;

private:
    std::array<std::uint8_t, 7> result_{};
};

/// The vectors of 05-sensors.json have four decimals.
inline bool is_rounded(double rounded, float value) {
    constexpr double kHalfOfLastPlace = 0.5e-4;
    constexpr double kReserve = 2e-6;  // single precision near 100 degrees
    return std::fabs(rounded - static_cast<double>(value)) <= kHalfOfLastPlace + kReserve;
}

/// A sensor after the measurements it was given one after another, with every fix off.
class MeasuringSensor {
public:
    explicit MeasuringSensor(float offset_k = 0.0F);
    void measure(std::uint32_t temperature_raw, std::uint32_t humidity_raw);
    [[nodiscard]] const control::BuiltinSensor& sensor() const { return sensor_; }

private:
    std::uint32_t now_ms_ = 1000;
    BusStandIn bus_;
    control::BuiltinSensor sensor_;
};

}  // namespace ot3::test
