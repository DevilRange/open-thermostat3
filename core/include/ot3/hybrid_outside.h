#pragma once

#include <cstdint>

#include "ot3/hybrid_deviations.h"
#include "ot3/hybrid_math.h"
#include "ot3/hybrid_settings.h"
#include "ot3/hybrid_time_mark.h"

namespace ot3::hybrid {

/// Filters of the outside temperature (spec 04, 4.2). Without a value they stand still.
class OutsideFilter {
public:
    explicit OutsideFilter(const HybridDeviations& deviations)
        : limit_needs_outside_(deviations.limit_needs_outside), lost_stays_lost_(deviations.lost_outside_stays_lost) {}
    OutsideFilter(float first_stage_c, float second_stage_c)
        : first_stage_c_(first_stage_c), second_stage_c_(second_stage_c) {}

    void update(std::uint32_t now_ms, float outside_c, float dt_s, const Settings& settings);
    /// To be called in every pass without `update`.
    void skip(std::uint32_t now_ms);

    /// A value was seen in the last 4 hours.
    [[nodiscard]] bool valid(std::uint32_t now_ms) const;
    /// The short filter with its lag compensated.
    [[nodiscard]] float current_c() const;
    /// The long filter, as slow as the building.
    [[nodiscard]] float mean_c() const { return mean_c_; }
    /// The same for the heating limit, which must not hold because of a value that was lost (B186).
    [[nodiscard]] float mean_for_limit_c(std::uint32_t now_ms) const {
        return limit_needs_outside_ && !valid(now_ms) ? kNoValue : mean_c_;
    }

private:
    bool limit_needs_outside_ = false;
    bool lost_stays_lost_ = false;

    float first_stage_c_ = kNoValue;
    float second_stage_c_ = kNoValue;
    float mean_c_ = kNoValue;
    std::uint32_t last_value_ms_ = 0;
    /// The longest time without a value since the last one. It stays when the counter starts anew.
    std::uint32_t gap_ms_ = 0;
};

}  // namespace ot3::hybrid
