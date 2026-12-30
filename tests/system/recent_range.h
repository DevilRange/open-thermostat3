#pragma once

#include <cstdint>
#include <deque>

namespace ot3::sim {

/// Lowest and highest of the values that were valid in the last while. A value is valid until the next one comes.
class RecentRange {
public:
    void clear() {
        lowest_.clear();
        highest_.clear();
    }
    void add(std::int64_t now_ms, double value) {
        while (!lowest_.empty() && lowest_.back().value >= value) {
            lowest_.pop_back();
        }
        while (!highest_.empty() && highest_.back().value <= value) {
            highest_.pop_back();
        }
        lowest_.push_back({.at_ms = now_ms, .value = value});
        highest_.push_back({.at_ms = now_ms, .value = value});
    }
    /// The last value has been valid until now.
    void extend(std::int64_t now_ms) {
        if (!empty()) {
            add(now_ms, lowest_.back().value);
        }
    }
    /// The last value is never forgotten.
    void forget_before(std::int64_t ms) {
        forget(lowest_, ms);
        forget(highest_, ms);
    }
    [[nodiscard]] bool empty() const { return lowest_.empty(); }
    [[nodiscard]] double lowest() const { return lowest_.front().value; }
    [[nodiscard]] double highest() const { return highest_.front().value; }

private:
    struct Sample {
        std::int64_t at_ms = 0;
        double value = 0.0;
    };

    static void forget(std::deque<Sample>& samples, std::int64_t ms) {
        while (samples.size() > 1 && samples.front().at_ms < ms) {
            samples.pop_front();
        }
    }

    std::deque<Sample> lowest_;   // values rise from front to back
    std::deque<Sample> highest_;  // values fall
};

}  // namespace ot3::sim
