#pragma once

#include <bit>
#include <cstdint>

#include "ot3/elapsed.h"
#include "ot3/hybrid_units.h"

namespace ot3::hybrid {

/// A stored point in time. As in the original, 0 means "not set", so a time stored in the one millisecond in which the
/// counter is exactly 0 is lost (spec 04, 2.1).
class TimeMark {
public:
    void set(std::uint32_t time_ms) { time_ms_ = time_ms; }
    void clear() { time_ms_ = 0; }
    [[nodiscard]] bool is_set() const { return time_ms_ != 0; }

    /// Time since the mark; if it is not set, since the counter was 0.
    [[nodiscard]] std::uint32_t elapsed_ms(std::uint32_t now_ms) const { return ot3::elapsed_ms(now_ms, time_ms_); }

    /// For an end time: it is set and still to come. 24.9 days after the end this is true again (spec 04, H8).
    [[nodiscard]] bool is_ahead(std::uint32_t now_ms) const {
        return is_set() && std::bit_cast<std::int32_t>(time_ms_ - now_ms) > 0;
    }

    /// For an end time: forgets it once it has passed, so that it does not come back.
    void clear_if_passed(std::uint32_t now_ms) {
        if (!is_ahead(now_ms)) {
            clear();
        }
    }

private:
    std::uint32_t time_ms_ = 0;
};

/// A time span in seconds, rounded once as in the original.
[[nodiscard]] inline float to_seconds(std::uint32_t span_ms) {
    return static_cast<float>(span_ms) / static_cast<float>(kMsInSecond);
}

}  // namespace ot3::hybrid
