#pragma once

#include <cstdint>
#include <optional>

#include "ot3/deviations.h"
#include "ot3/fallback_limits.h"
#include "ot3/sensor_rules.h"

namespace ot3::control {

/// What became of a pushed value, looked at in this order. The original does not tell the sender (B157).
enum class PushResult : std::uint8_t {
    Taken,
    OutOfRange,   ///< or no number, see Deviations::pushed_range_checked
    OtherSource,  ///< another source is chosen
    Outdated,     ///< the broker had kept it, and there has been a value since the start
    Jump,         ///< too far from the last value; the next one counts
};

/// How a value came. An MQTT broker can keep the last message of a topic without a time limit, and hands it out at
/// every connection: nobody knows how old it is.
enum class Arrival : std::uint8_t { Live, Kept };

/// A temperature pushed over MQTT or REST, for the room or the outside (spec 01, 4.2 and 4.4). One age limit for both.
class PushedTemperature {
public:
    explicit PushedTemperature(const Deviations& deviations)
        : deviations_(deviations),
          limit_ms_(deviations.pushed_lasts_longer ? fallback::kPushedLimitMs : fallback::kPushedLimitOfOriginalMs),
          freshness_(limit_ms_) {}

    /// Values count only while the source is selected.
    void enable(bool enabled) { enabled_ = enabled; }
    /// It has become the room source.
    void chosen();
    /// Takes a value from outside, unchecked.
    [[nodiscard]] PushResult push(std::uint32_t now_ms, float value_c, Arrival arrival = Arrival::Live);
    /// To be called in every settings pass, chosen or not.
    void update(std::uint32_t now_ms);

    [[nodiscard]] SensorReading reading(std::uint32_t now_ms) const;
    /// Since the last value that was taken or kept the one in use alive, see Freshness::age_ms().
    [[nodiscard]] std::optional<std::uint32_t> age_ms(std::uint32_t now_ms) const { return freshness_.age_ms(now_ms); }

    /// So many values were taken since the start, modulo 2^32: whether one came since the last look.
    [[nodiscard]] std::uint32_t taken() const { return taken_; }

private:
    [[nodiscard]] bool is_acceptable(float value_c) const;
    [[nodiscard]] bool is_jump(float value_c) const;
    void renew(std::uint32_t now_ms);
    /// The value came after the pass of `now_ms` had read the clock.
    [[nodiscard]] bool is_ahead_of(std::uint32_t now_ms) const;

    Deviations deviations_;
    std::uint32_t limit_ms_;
    Freshness freshness_;
    std::uint32_t value_ms_ = 0;
    std::uint32_t taken_ = 0;
    float value_c_ = 0.0F;
    bool enabled_ = false;
    bool has_value_ = false;
    bool may_be_ahead_ = false;  // no pass has begun since the value came
    bool jump_ignored_ = false;  // the push before was ignored as a jump, so the next one is believed
    bool is_kept_ = false;       // the value in use may be of any age, so nothing is compared with it (B184)
};

}  // namespace ot3::control
