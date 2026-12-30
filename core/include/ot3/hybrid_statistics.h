#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "ot3/hybrid_deviations.h"
#include "ot3/hybrid_math.h"
#include "ot3/hybrid_pass.h"
#include "ot3/hybrid_time_mark.h"

namespace ot3::hybrid {

/// Figures for the diagnostics page (spec 04, 4.14). They control nothing.
class Statistics {
public:
    explicit Statistics(const HybridDeviations& deviations)
        : covers_24_hours_(deviations.statistics_cover_24_hours),
          joins_burns_(deviations.hot_water_does_not_split_burns) {}

    void step(const Pass& pass);

    /// Burner starts for the heating in this hour and the 23 before, at most 65535. The original counts since the start
    /// of the thermostat, and goes back to 0 after 65535 (spec 04, H7).
    [[nodiscard]] std::uint16_t starts() const { return sum(starts_); }
    [[nodiscard]] std::uint16_t burn_minutes() const { return sum(burn_minutes_); }
    [[nodiscard]] float mean_burn_s() const { return mean_burn_s_; }
    /// Share of the burn time with a return cool enough for condensing.
    [[nodiscard]] float cool_return_percent() const { return cool_return_percent_; }
    /// Root of the mean squared room error.
    [[nodiscard]] float room_error_k() const;

private:
    static constexpr std::size_t kHours = 24;
    using Counters = std::array<std::uint16_t, kHours>;

    [[nodiscard]] static std::uint16_t sum(const Counters& counters);
    void follow_the_clock(std::uint32_t now_ms);
    static void start_next_hour(Counters& counters);
    void count_burn(const Pass& pass);

    bool covers_24_hours_;
    bool joins_burns_;

    Counters starts_{};  ///< the first one is the present hour
    Counters burn_minutes_{};
    bool counting_ = false;
    std::uint32_t hour_start_ms_ = 0;

    float carried_s_ = 0.0F;
    bool burning_ = false;
    TimeMark burn_start_;
    float hot_water_s_ = 0.0F;  ///< time within the burn that was used for hot water
    float mean_burn_s_ = kNoValue;
    float cool_return_percent_ = kNoValue;
    float mean_square_error_ = kNoValue;
};

}  // namespace ot3::hybrid
