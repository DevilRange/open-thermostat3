#pragma once

#include <algorithm>
#include <cstdint>

namespace ot3::sim {

/// Adds up the time in which something is wrong. Good time takes away only a share of it, so a short pause now and then
/// does not hide a lasting fault.
class Level {
public:
    /// With `drain` 0.1, up to a tenth of the time may be wrong for ever.
    explicit Level(double drain) : drain_(drain) {}
    void set_drain(double drain) { drain_ = drain; }

    /// To be called in every tick. True while more than `limit_ms` have come together.
    bool update(std::int64_t tick_ms, bool wrong, std::int64_t limit_ms) {
        const auto tick = static_cast<double>(tick_ms);
        const auto limit = static_cast<double>(limit_ms);
        level_ms_ = std::clamp(level_ms_ + (wrong ? tick : -tick * drain_), 0.0, limit + kMostAboveMs);
        return level_ms_ > limit;
    }
    [[nodiscard]] std::int64_t wrong_ms() const { return static_cast<std::int64_t>(level_ms_); }

private:
    static constexpr double kMostAboveMs = 60'000.0;  // so that it is over soon after the fault

    double drain_;
    double level_ms_ = 0.0;
};

/// How long a condition has been true without a break.
class Duration {
public:
    /// To be called in every tick. Returns the milliseconds since the condition became true, 0 while it is false.
    std::int64_t update(std::int64_t now_ms, bool condition) {
        if (!condition) {
            since_ms_ = -1;
            return 0;
        }
        if (since_ms_ < 0) {
            since_ms_ = now_ms;
        }
        return now_ms - since_ms_;
    }

private:
    std::int64_t since_ms_ = -1;
};

}  // namespace ot3::sim
