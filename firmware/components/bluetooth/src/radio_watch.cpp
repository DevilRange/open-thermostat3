#include "ot3/bluetooth/radio_watch.h"

#include <algorithm>
#include <utility>

#include "ot3/elapsed.h"

namespace ot3::bluetooth {

void RadioWatch::asked(std::uint32_t now_ms, Work work, bool has_begun) {
    Clock& clock = work == Work::Scan ? scan_ : connection_;
    if (has_begun) {
        // NimBLE does not begin a second one before the first has ended.
        clock = {.refused_since_ms = std::nullopt, .has_begun = true, .has_ended = clock.has_begun || clock.has_ended};
    } else if (!clock.refused_since_ms) {
        clock.refused_since_ms = now_ms;
    }
}

bool RadioWatch::has_ended(Clock& clock, bool is_running) {
    const bool ends_now = clock.has_begun && !is_running;
    clock.has_begun = clock.has_begun && is_running;
    return std::exchange(clock.has_ended, false) || ends_now;
}

/// The page starts a search in the middle of a pass, so later than `now_ms`.
bool RadioWatch::is_over(std::uint32_t now_ms, const Clock& clock) const {
    return clock.refused_since_ms && stamp_age_ms(now_ms, *clock.refused_since_ms) >= wait_ms_;
}

RadioWatch::Notice RadioWatch::pass(std::uint32_t now_ms, const State& state) {
    if (!state.is_ready) {  // NimBLE is at it already
        scan_ = {};
        connection_ = {};
        return {};
    }
    // Something that hangs also keeps those away who ask only now and then, as the search of the user does. A scan that
    // somebody wants does not hang.
    const bool is_held = state.is_connecting || (state.is_scanning && !state.wants_scan);
    if (!state.wants_scan && !is_held) {
        scan_.refused_since_ms.reset();
    }
    if (!state.wants_connection && !is_held) {
        connection_.refused_since_ms.reset();
    }
    const bool scan_has_ended = has_ended(scan_, state.is_scanning);
    const bool attempt_has_ended = has_ended(connection_, state.is_connecting);
    if (scan_has_ended || attempt_has_ended) {
        wait_ms_ = kFirstWaitMs;
        const std::uint32_t resets = std::exchange(resets_, 0);
        return {.news = resets > 0 ? News::WorksAgain : News::None, .resets = resets};
    }
    if (!is_over(now_ms, scan_) && !is_over(now_ms, connection_)) {
        return {};
    }
    scan_ = {};
    connection_ = {};
    wait_ms_ = std::min(2 * wait_ms_, kLongestWaitMs);
    return {.news = News::ResetNow, .resets = ++resets_};
}

}  // namespace ot3::bluetooth
