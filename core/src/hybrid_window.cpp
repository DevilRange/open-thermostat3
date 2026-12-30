#include "ot3/hybrid_window.h"

#include "ot3/hybrid_math.h"

namespace ot3::hybrid {

void WindowDetector::step(const Pass& pass, const Settings& settings) {
    constexpr float kLongestS = 120.0F;  // spec 04, 4.8
    constexpr float kShortestS = 5.0F;
    constexpr float kFastDrop = -0.000667F;  // K/s, 2.4 K/h

    if (!settings.detect_open_window || waits(pass)) {
        open_until_.clear();
        forget_drops();
        return;
    }
    const float room = pass.in.room_c;
    const std::uint32_t now = pass.in.now_ms;
    if (!known(room)) {
        return;
    }
    const float elapsed = to_seconds(reference_time_.elapsed_ms(now));
    if (!known(reference_c_) || !reference_time_.is_set() || elapsed > kLongestS) {
        drops_ = 0;
    } else {
        if (room == reference_c_ || elapsed < kShortestS) {
            return;
        }
        const float rate = (room - reference_c_) / elapsed;
        if (rate < kFastDrop) {
            count_drop(pass);
        } else {
            drops_ = 0;
            if (rate >= 0.0F) {
                open_until_.clear();
            }
        }
    }
    reference_c_ = room;
    reference_time_.set(now);
}

void WindowDetector::forget_drops() {
    reference_c_ = kNoValue;
    drops_ = 0;
}

void WindowDetector::count_drop(const Pass& pass) {
    constexpr std::uint8_t kEnoughDrops = 3;  // spec 04, 4.8
    constexpr float kSmallestDropOfOriginalK = 0.1F;
    constexpr float kSmallestDropK = 0.5F;  // spec 04, H2 `WINDOW_MIN_DROP`
    constexpr std::uint32_t kOpenMs = 1'800'000;

    if (!pass.in.heating_enabled || !pass.in.boiler.ch_active) {
        drops_ = 0;
        return;
    }
    if (drops_ == 0) {
        room_before_drops_c_ = reference_c_;
    }
    ++drops_;
    const float smallest_drop = needs_real_drop_ ? kSmallestDropK : kSmallestDropOfOriginalK;
    if (drops_ >= kEnoughDrops && room_before_drops_c_ - pass.in.room_c >= smallest_drop) {
        open_until_.set(pass.in.now_ms + kOpenMs);
    }
}

}  // namespace ot3::hybrid
