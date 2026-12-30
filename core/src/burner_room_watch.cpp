#include "ot3/burner_room_watch.h"

#include <algorithm>

#include "ot3/elapsed.h"

namespace ot3::control {

bool RoomWatch::finds_fast_room(const Pass& pass) {
    // F05, "A room that cools too fast".
    constexpr std::uint32_t kWatchMs = 30 * 60'000;
    constexpr float kBeyondLimitK = 0.1F;
    constexpr float kLeastBadK = 0.25F;
    constexpr std::uint8_t kBadInARow = 2;

    if (!watching_) {
        return false;
    }
    if (pass.is_without_verdict || pass.target_c != target_c_) {
        watching_ = false;
        return false;
    }
    if (pass.too_cool_k >= std::max(pass.limit_k + kBeyondLimitK, kLeastBadK)) {
        watching_ = false;
        ++bad_in_a_row_;
        if (bad_in_a_row_ < kBadInARow) {
            return false;
        }
        bad_in_a_row_ = 0;
        return true;
    }
    if (has_elapsed(pass.now_ms, from_ms_, kWatchMs)) {
        end_as_good();
    }
    return false;
}

void RoomWatch::begin(std::uint32_t now_ms, float target_c) {
    watching_ = true;
    from_ms_ = now_ms;
    target_c_ = target_c;
}

void RoomWatch::end_as_good() {
    if (watching_) {
        watching_ = false;
        bad_in_a_row_ = 0;
    }
}

}  // namespace ot3::control
