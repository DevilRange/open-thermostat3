#pragma once

#include <cstdint>
#include <optional>

#include "ot3/deviations.h"
#include "ot3/fallback_limits.h"
#include "ot3/sensor_rules.h"

namespace ot3::control {

/// One attempt to fetch a measurement from the AHT20.
struct RawMeasurement {
    enum class Status : std::uint8_t { Done, Busy, Failed };
    Status status = Status::Failed;     ///< `Done` only if the checksum was right
    std::uint32_t temperature_raw = 0;  ///< 20 bits
    std::uint32_t humidity_raw = 0;     ///< 20 bits
};

/// The driver behind the built-in sensor. The calls return within the transfer time-outs of spec 05b, section 4.
class BuiltinSensorPort {
public:
    BuiltinSensorPort() = default;
    BuiltinSensorPort(const BuiltinSensorPort&) = delete;
    BuiltinSensorPort& operator=(const BuiltinSensorPort&) = delete;
    BuiltinSensorPort(BuiltinSensorPort&&) = delete;
    BuiltinSensorPort& operator=(BuiltinSensorPort&&) = delete;

    [[nodiscard]] virtual bool initialise() = 0;
    [[nodiscard]] virtual bool start_measurement() = 0;
    [[nodiscard]] virtual RawMeasurement read_measurement() = 0;

protected:
    ~BuiltinSensorPort() = default;
};

/// Temperature for a raw value of 20 bits, without offset.
[[nodiscard]] float builtin_temperature(std::uint32_t temperature_raw);

/// Humidity for a raw value of 20 bits, cut to whole percent.
[[nodiscard]] std::uint8_t builtin_humidity(std::uint32_t humidity_raw);

/// When the built-in sensor is polled and what its value is worth (spec 01, 4.2). Polls alternate between starting a
/// measurement and reading it, so there is a new value about every 10 s.
class BuiltinSensor {
public:
    explicit BuiltinSensor(const Deviations& deviations)
        : deviations_(deviations), freshness_(fallback::kWiredSensorLimitMs) {}

    /// It has become the room source.
    void chosen() { freshness_.source_chosen(); }
    /// Acts from the next measurement on.
    void set_offset(float offset_k) { offset_k_ = offset_k; }
    /// Acts on the present value too. For a sensor that was read before it became the room source.
    void correct_present_value();
    /// To be called in every settings pass, chosen or not.
    void update(std::uint32_t now_ms) { freshness_.update(now_ms); }
    /// To be called after that as long as it is to be read.
    void poll(std::uint32_t now_ms, BuiltinSensorPort& port);

    [[nodiscard]] SensorReading reading() const;
    [[nodiscard]] float offset() const { return offset_k_; }
    /// See Freshness::age_ms().
    [[nodiscard]] std::optional<std::uint32_t> age_ms(std::uint32_t now_ms) const { return freshness_.age_ms(now_ms); }
    /// The value of reading() without the offset.
    [[nodiscard]] float measured_c() const { return measured_c_; }
    /// Belongs to the temperature of reading(); 0 before the first one.
    [[nodiscard]] std::uint8_t humidity_percent() const { return humidity_percent_; }

private:
    [[nodiscard]] bool poll_is_due(std::uint32_t now_ms) const;
    void start_measurement(BuiltinSensorPort& port);
    void take(const RawMeasurement& measurement, std::uint32_t now_ms);

    Deviations deviations_;
    Freshness freshness_;
    std::uint32_t last_poll_ms_ = 0;
    float offset_k_ = 0.0F;
    float measured_c_ = 0.0F;
    float value_c_ = 0.0F;  // with the offset of its time
    std::uint8_t humidity_percent_ = 0;
    bool polled_ = false;
    bool contacted_ = false;
    bool measuring_ = false;
    bool has_value_ = false;
};

}  // namespace ot3::control
