#include "ot3/ot_dhw_boost.h"

#include "ot3/elapsed.h"
#include "ot3/ot_time.h"

namespace ot3::link {

namespace {

constexpr std::uint32_t kMsPerMinute = 60'000;

}  // namespace

void DhwBoost::start(std::uint32_t now_ms, std::uint16_t minutes, float setpoint_c) {
    end_ms_ = now_ms + (minutes * kMsPerMinute);
    if (end_ms_ == 0) {
        end_ms_ = 1;  // 0 means "none"
    }
    temperature_c_ = setpoint_c;
}

void DhwBoost::update(std::uint32_t now_ms) {
    if (ends_for_good_ && !is_active(now_ms)) {
        end_ms_ = 0;
    }
}

bool DhwBoost::is_active(std::uint32_t now_ms) const {
    return end_ms_ != 0 && is_later(end_ms_, now_ms, true);  // by difference in the original too
}

}  // namespace ot3::link
