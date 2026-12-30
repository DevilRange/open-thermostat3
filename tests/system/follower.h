#pragma once

#include <cstdint>
#include <optional>
#include <sstream>
#include <string>

#include "thermostat_port.h"
#include "truth.h"

namespace ot3::sim {

[[nodiscard]] constexpr double in_seconds(std::int64_t ms) {
    return static_cast<double>(ms) / static_cast<double>(kSecondMs);
}

/// How much too cold the room is for the thermostat.
[[nodiscard]] inline double error_of(const Truth& truth, const ThermostatState& state) {
    return static_cast<double>(truth.settings.room_setpoint_c) - static_cast<double>(state.room_c);
}

/// All parts in one text.
template <typename... Parts>
[[nodiscard]] std::string sentence(const Parts&... parts) {
    std::ostringstream text;
    (text << ... << parts);
    return text.str();
}

/// A number that a controller moves in small steps, at most every ten seconds. Whatever moves it more than it may adds
/// up; small errors of the calculation here are forgotten again.
class Follower {
public:
    explicit Follower(double most_k) : most_k_(most_k) {}

    void begin(double value) { *this = Follower{most_k_, value}; }
    [[nodiscard]] bool has_begun() const { return value_.has_value(); }
    [[nodiscard]] double last_move_k() const { return last_move_k_; }
    /// To be called in every tick with what may be added in it, at least and at most. False if it has moved otherwise.
    [[nodiscard]] bool follows(double value, double lowest_k, double highest_k, std::int64_t tick_ms);
    /// A jump that has a reason of its own.
    void accept(double value) { begin(value); }
    /// It is not shown now, but may go on moving.
    void wait(double lowest_k, double highest_k) {
        lowest_k_ += lowest_k;
        highest_k_ += highest_k;
    }

private:
    Follower(double most_k, double value) : most_k_(most_k), value_(value) {}

    double most_k_;
    std::optional<double> value_;
    double lowest_k_ = 0.0;  // that it may have moved since it was shown last
    double highest_k_ = 0.0;
    double above_k_ = 0.0;  // so far it has moved more than it may; below 0: it may still catch up on this
    double below_k_ = 0.0;
    double last_move_k_ = 0.0;
};

}  // namespace ot3::sim
