#include "ot3/hybrid_statistics.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

#include "ot3/elapsed.h"
#include "ot3/hybrid_units.h"

namespace ot3::hybrid {

void Statistics::step(const Pass& pass) {
    constexpr float kBurnsInMean = 60.0F;  // spec 04, 4.14
    constexpr float kErrorFilterS = 3600.0F;

    if (covers_24_hours_) {
        follow_the_clock(pass.in.now_ms);
    }
    const bool interrupted = joins_burns_ && burning_ && !pass.ch_burning && pass.in.boiler.hot_water_active;
    if (pass.ch_burning) {
        count_burn(pass);
    } else if (interrupted) {
        hot_water_s_ += pass.dt_s;
    } else if (burning_) {
        const float burn_s = to_seconds(burn_start_.elapsed_ms(pass.in.now_ms)) - hot_water_s_;
        filter(mean_burn_s_, kBurnsInMean, burn_s, 1.0F);
    }
    burning_ = pass.ch_burning || interrupted;
    filter(mean_square_error_, kErrorFilterS, pass.error_k * pass.error_k, pass.dt_s);
}

void Statistics::follow_the_clock(std::uint32_t now_ms) {
    if (!counting_ || elapsed_ms(now_ms, hour_start_ms_) >= kHours * kMsInHour) {
        starts_ = {};
        burn_minutes_ = {};
        counting_ = true;
        hour_start_ms_ = now_ms;
    }
    while (has_elapsed(now_ms, hour_start_ms_, kMsInHour)) {
        start_next_hour(starts_);
        start_next_hour(burn_minutes_);
        hour_start_ms_ += kMsInHour;
    }
}

void Statistics::start_next_hour(Counters& counters) {
    std::shift_right(counters.begin(), counters.end(), 1);
    counters.front() = 0;
}

std::uint16_t Statistics::sum(const Counters& counters) {
    constexpr std::uint32_t kLargest = std::numeric_limits<std::uint16_t>::max();
    return static_cast<std::uint16_t>(
        std::min(std::accumulate(counters.begin(), counters.end(), std::uint32_t{0}), kLargest));
}

void Statistics::count_burn(const Pass& pass) {
    constexpr float kCondensingReturnC = 54.0F;  // spec 04, 4.14
    constexpr float kReturnFilterS = 60.0F;

    if (!burning_) {
        ++starts_.front();
        burn_start_.set(pass.in.now_ms);
        hot_water_s_ = 0.0F;
    }
    carried_s_ += pass.dt_s;
    if (carried_s_ >= kSecondsPerMinute) {
        ++burn_minutes_.front();
        carried_s_ -= kSecondsPerMinute;
    }
    const float return_c = pass.in.boiler.return_c;
    if (known(return_c)) {
        filter(cool_return_percent_, kReturnFilterS, return_c < kCondensingReturnC ? kPercent : 0.0F, pass.dt_s);
    }
}

float Statistics::room_error_k() const {
    return std::sqrt(mean_square_error_);
}

}  // namespace ot3::hybrid
