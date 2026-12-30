#pragma once

#include <cstdint>
#include <limits>

#include "scenario.h"
#include "truth.h"

namespace ot3::sim {

/// True while a condition holds and for some time after it.
class Lately {
public:
    explicit Lately(std::int64_t after_ms) : after_ms_(after_ms) {}

    bool update(std::int64_t now_ms, bool condition) {
        until_ms_ = condition ? now_ms + after_ms_ : until_ms_;
        return now_ms <= until_ms_;
    }

private:
    std::int64_t after_ms_;
    std::int64_t until_ms_ = -1;
};

/// Notices every start of the thermostat.
class StartWatch {
public:
    /// True in the first tick after a start, the very first start included.
    bool update(const Truth& truth) {
        const bool started = truth.running_ms > 0 && truth.running_ms <= last_running_ms_;
        last_running_ms_ = truth.running_ms > 0 ? truth.running_ms : std::numeric_limits<std::int64_t>::max();
        return started;
    }

private:
    std::int64_t last_running_ms_ = std::numeric_limits<std::int64_t>::max();
};

/// The time in which a stored integral is taken over: from a start until shortly after the first network, and clock if
/// asked for. That can be hours (spec 01, 4.12).
class TakeOver {
public:
    /// True during it. The very first start has nothing stored.
    bool update(const Truth& truth, bool needs_clock) {
        constexpr std::int64_t kTakenAfterMs = 60 * kSecondMs;
        if (starts_.update(truth)) {
            waits_ = ++start_count_ > 1;
            there_since_ms_ = -1;
        }
        const bool there = truth.input->network && (!needs_clock || truth.input->clock.valid);
        if (waits_ && there && there_since_ms_ < 0) {
            there_since_ms_ = truth.now_ms;
        }
        waits_ = waits_ && (there_since_ms_ < 0 || truth.now_ms - there_since_ms_ <= kTakenAfterMs);
        return waits_;
    }

private:
    StartWatch starts_;
    int start_count_ = 0;
    std::int64_t there_since_ms_ = -1;
    bool waits_ = false;
};

/// True from shortly before the wrap of the millisecond counter until the next restart.
class WrapWatch {
public:
    bool update(const Truth& truth) {
        constexpr std::uint32_t kReserveMs = 15'000;
        const bool near = truth.input->now_ms > std::numeric_limits<std::uint32_t>::max() - kReserveMs;
        const bool started = starts_.update(truth);
        passed_ = near || (passed_ && !started);
        return passed_;
    }

private:
    StartWatch starts_;
    bool passed_ = false;
};

}  // namespace ot3::sim
