#include "ot3/hybrid_outside.h"

#include <algorithm>
#include <cmath>

#include "ot3/elapsed.h"
#include "ot3/hybrid_time_mark.h"
#include "ot3/hybrid_units.h"

namespace ot3::hybrid {
namespace {

constexpr std::uint32_t kHoldMs = 14'400'000;  // spec 04, 4.2

float time_constant_s(float hours) {
    return std::max(hours * kSecondsPerHour, 1.0F);
}

}  // namespace

void OutsideFilter::update(std::uint32_t now_ms, float outside_c, float dt_s, const Settings& settings) {
    skip(now_ms);
    if (!known(outside_c)) {
        return;
    }
    // After a loss the long filter takes the time without a value as one step. With the old mean the heating limit
    // would hold for hours more.
    const bool was_lost = limit_needs_outside_ && gap_ms_ > kHoldMs;
    const float mean_dt_s = was_lost ? to_seconds(gap_ms_) : dt_s;
    const float short_s = time_constant_s(settings.outside_filter_h);
    filter(first_stage_c_, short_s, outside_c, dt_s);
    filter(second_stage_c_, short_s, first_stage_c_, dt_s);
    filter(mean_c_, time_constant_s(settings.building_time_constant_h), outside_c, mean_dt_s);
    last_value_ms_ = now_ms;
    gap_ms_ = 0;
}

void OutsideFilter::skip(std::uint32_t now_ms) {
    gap_ms_ = std::max(gap_ms_, elapsed_ms(now_ms, last_value_ms_));
}

bool OutsideFilter::valid(std::uint32_t now_ms) const {
    const bool is_lost = lost_stays_lost_ && gap_ms_ > kHoldMs;
    return known(first_stage_c_) && !is_lost && elapsed_ms(now_ms, last_value_ms_) <= kHoldMs;
}

float OutsideFilter::current_c() const {
    constexpr float kTwo = 2.0F;
    return std::fma(first_stage_c_, kTwo, -second_stage_c_);
}

}  // namespace ot3::hybrid
