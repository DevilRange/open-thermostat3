#include "ot3/room_filter.h"

#include <cmath>

namespace ot3::control {

void RoomFilter::set_factor(float factor) {
    const bool usable = factor > 0.0F && factor <= 1.0F;  // false for NaN
    factor_ = usable || !deviations_.filter_factor_checked ? factor : defaults::kRoomFilterFactor;
}

void RoomFilter::step(float room_c) {
    // Not with a factor that is no number: it would break the filter again in every second pass.
    const bool broken = deviations_.filter_recovers && std::isfinite(factor_) && !std::isfinite(filtered_c_);
    filtered_c_ = known_ && !broken ? std::fma(factor_, room_c - filtered_c_, filtered_c_) : room_c;
    known_ = true;
}

}  // namespace ot3::control
