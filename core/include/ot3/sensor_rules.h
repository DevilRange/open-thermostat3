#pragma once

#include <cstdint>
#include <optional>

namespace ot3::control {

/// What a room temperature source says when the settings pass asks it (spec 01, 4.2). "Ready and not good" is a failed
/// sensor.
struct SensorReading {
    bool ready = false;  ///< it has something to say
    bool good = false;   ///< the value can be trusted now
    float value_c = 0.0F;
};

struct TemperatureRange {
    float lowest_c;
    float highest_c;
};

/// True for a value inside the range, limits included; false for NaN.
[[nodiscard]] constexpr bool contains(const TemperatureRange& range, float value_c) {
    return value_c >= range.lowest_c && value_c <= range.highest_c;
}

// What each way of measuring may report (spec 05b, section 3); anything else is no value. Why they differ:
// docs/design-decisions.md, no. 76.
inline constexpr TemperatureRange kBuiltinRange{.lowest_c = -40.0F, .highest_c = 125.0F};
inline constexpr TemperatureRange kExternalRange{.lowest_c = -55.0F, .highest_c = 125.0F};
inline constexpr TemperatureRange kWeatherRange{.lowest_c = -50.0F, .highest_c = 85.0F};
/// Pushed over MQTT or HTTP (spec 01, H12), and from a Bluetooth thermometer (design decision 76).
inline constexpr TemperatureRange kReportedRange{.lowest_c = -40.0F, .highest_c = 85.0F};

/// Correction for a number of steps of 0.05 K, or nothing if it is beyond +/-6.3 K; then the correction before stays.
[[nodiscard]] std::optional<float> offset_from_steps(std::int8_t steps);

/// Tells how long a source has been silent. Once expired it stays so until the next value, also across the wrap of the
/// counter.
class Freshness {
public:
    explicit Freshness(std::uint32_t limit_ms) : limit_ms_(limit_ms) {}

    /// The source was chosen. A value that is still fresh goes on counting; otherwise the full time for a new one
    /// starts with the next update.
    void source_chosen();
    void value_arrived(std::uint32_t now_ms);
    /// To be called in every settings pass, also while the source is not in use.
    void update(std::uint32_t now_ms);

    [[nodiscard]] bool fresh() const { return state_ == State::Fresh; }
    /// No value for longer than the limit, or none at all since the start or the choice of the source.
    [[nodiscard]] bool expired() const { return state_ == State::Expired; }
    /// Time since the last value, for display; nothing before the first one. It goes on when the value has expired and
    /// when the source is chosen, and stays at kOldestMs, so that it does not begin again at the wrap.
    [[nodiscard]] std::optional<std::uint32_t> age_ms(std::uint32_t now_ms) const;

    static constexpr std::uint32_t kOldestMs = 24U * 86'400'000U;  // 24 days, below half of the counter

private:
    enum class State : std::uint8_t { NotStarted, Waiting, Fresh, Expired };

    std::uint32_t limit_ms_;
    std::uint32_t since_ms_ = 0;
    std::optional<std::uint32_t> value_ms_;
    bool is_oldest_ = false;  // the age has come to kOldestMs
    State state_ = State::NotStarted;
};

}  // namespace ot3::control
