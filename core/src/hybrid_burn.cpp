#include "ot3/hybrid_burn.h"

#include <cmath>

#include "ot3/hybrid_math.h"
#include "ot3/hybrid_units.h"

namespace ot3::hybrid {

bool BurnTracker::step(const Pass& pass, float demand_c, float last_flow_c) {
    constexpr std::uint32_t kSettleMs = 120'000;  // spec 04, 4.9, also the next two
    constexpr float kSettledK = 2.0F;
    constexpr float kReturnFilterS = 300.0F;

    const std::uint32_t now = pass.in.now_ms;
    if (!hour_start_.is_set() || hour_start_.elapsed_ms(now) >= kMsInHour) {
        hour_start_.set(now);
        starts_ = 0;
    }
    const bool starts = pass.ch_burning && !burning_;
    if (starts) {
        burn_start_.set(now);
        ++starts_;
    } else if (pass.ch_burning) {
        if (burn_ms(now) > kSettleMs && std::fabs(demand_c - last_flow_c) < kSettledK) {
            learn(pass);
        }
    } else if (burning_ && !hot_water_interrupts(pass)) {
        burn_before_s_ = last_burn_s_;
        burn_end_.set(now);
        last_burn_s_ = burn_ms(now) / kMsInSecond;
    }
    if (pass.ch_burning) {
        filter(return_mean_c_, kReturnFilterS, pass.in.boiler.return_c, pass.dt_s);
    }
    burning_ = pass.ch_burning;
    return starts;
}

void BurnTracker::learn(const Pass& pass) {
    if (waits_after_new_sensor_ && pass.new_sensor) {
        return;  // the demand may have jumped with the room value
    }
    constexpr float kSteadyFilterS = 600.0F;  // spec 04, 4.9
    constexpr float kLowestFilterS = 1200.0F;
    constexpr float kAboveMinimum = 5.0F;
    constexpr float kBelowFull = 95.0F;
    constexpr float kOffsetK = -3.0F;
    constexpr float kLowestPlausibleC = 30.0F;
    constexpr float kHighestPlausibleC = 90.0F;

    const BoilerSample& boiler = pass.in.boiler;
    filter(steady_flow_c_, kSteadyFilterS, boiler.flow_c, pass.dt_s);
    // false if one of the values is unknown
    if (boiler.min_modulation_percent + kAboveMinimum < boiler.modulation_percent &&
        boiler.modulation_percent < kBelowFull) {
        const float estimate = std::fma(boiler.flow_c, 1.0F - (boiler.modulation_percent / kPercent), kOffsetK);
        if (kLowestPlausibleC < estimate && estimate < kHighestPlausibleC) {
            filter(lowest_flow_c_, kLowestFilterS, estimate, pass.dt_s);
        }
    }
}

bool BurnTracker::short_burn_just_ended(std::uint32_t now_ms, std::uint32_t min_burn_s) const {
    constexpr std::uint32_t kJustMs = 2000;  // spec 04, 4.10, table
    return last_burn_s_ != 0 && last_burn_s_ < min_burn_s && burn_end_.is_set() &&
           burn_end_.elapsed_ms(now_ms) < kJustMs;
}

bool BurnTracker::burns_very_short() const {
    constexpr std::uint32_t kVeryShortS = 60;  // spec 04, 4.10, step 9
    return last_burn_s_ != 0 && last_burn_s_ < kVeryShortS && burn_before_s_ != 0 && burn_before_s_ < kVeryShortS;
}

}  // namespace ot3::hybrid
