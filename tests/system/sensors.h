#pragma once

#include <cstdint>
#include <optional>

#include "noise.h"
#include "scenario.h"

namespace ot3::sim {

/// What can be wrong with a sensor; the values of the `..._fault` knobs.
enum class SensorFault : std::uint8_t {
    None,
    Silent,
    Frozen,    ///< repeats its last value
    Spikes,    ///< now and then a wrong value: 85, 0, -40 or far too warm
    Zero,      ///< always 0.0
    Flaps,     ///< five minutes good, five minutes silent
    Nonsense,  ///< every minute another one, each twice, most of them impossible (spec 01, H12)
};

/// The thermostat has to ignore such a pushed value, and it is no sign of life (H12).
[[nodiscard]] bool is_nonsense(float value_c);

struct Reading {
    float value_c = 0.0F;
    bool is_wrong = false;  ///< the rules expect nothing definite from the thermostat after such a value
};

struct SensorQuality {
    double noise_k = 0.0;
    double step_k = 0.0;  ///< resolution
};

/// A thermometer that can be read at any time.
class Thermometer {
public:
    Thermometer(std::uint64_t seed, Stream stream, SensorQuality quality)
        : seed_(seed), stream_(stream), quality_(quality) {}

    /// Empty if the sensor does not answer.
    [[nodiscard]] std::optional<Reading> read(std::int64_t now_ms, double true_c, SensorFault fault);

private:
    [[nodiscard]] float measure(std::int64_t now_ms, double true_c) const;
    [[nodiscard]] Reading spiky(std::int64_t now_ms, float measured_c) const;

    std::uint64_t seed_;
    Stream stream_;
    SensorQuality quality_;
    std::optional<float> last_c_;
};

struct SendingRules {
    std::int64_t period_ms = kMinuteMs;
    double loss_percent = 0.0;
    std::int64_t longest_delay_ms = 0;
};

/// A thermometer that sends its value by itself, with delay and losses.
class Sender {
public:
    Sender(std::uint64_t seed, Stream stream, SensorQuality quality)
        : seed_(seed), stream_(stream), thermometer_(seed, stream, quality) {}

    /// To be called in every tick. A value if one arrives now.
    [[nodiscard]] std::optional<Reading> poll(std::int64_t now_ms, double true_c, SensorFault fault,
                                              const SendingRules& rules);

private:
    std::uint64_t seed_;
    Stream stream_;
    Thermometer thermometer_;
    std::int64_t next_ms_ = 0;
    std::int64_t arrives_ms_ = 0;
    std::optional<Reading> under_way_;
};

}  // namespace ot3::sim
