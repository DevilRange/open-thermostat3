#pragma once

#include <cstdint>
#include <optional>

#include "ot3/schedule_text.h"

/// Optimum start: a schedule point is started earlier, so that the room is warm in time (specs 03b, 4.6 and 04b, 4.3).
/// It works with every heating algorithm.
namespace ot3::schedule {

/// How many minutes before the point to start. `outside_c` is NaN if it is unknown.
[[nodiscard]] float lead_minutes(float minutes_per_k, float deficit_k, float outside_c, float most_minutes);

/// The learned warm-up rate after a warm-up that needed `observed` minutes per kelvin. Unlikely ones teach nothing.
[[nodiscard]] float learned_rate(float minutes_per_k, float observed);

class OptimumStart {
public:
    struct Input {
        bool enabled = false;  ///< setting OptStart
        std::int64_t now_s = 0;
        Point next;                     ///< the point that is waited for
        float target_c = 0.0F;          ///< its value within the limits of the room setpoint
        float setpoint_c = 0.0F;        ///< room setpoint
        float room_c = 0.0F;            ///< not filtered
        bool on_fallback = false;       ///< it comes from the built-in sensor, which stands in for the chosen one
        bool is_corrected = false;      ///< it does, and the learned difference is applied
        float outside_c = 0.0F;         ///< NaN = unknown
        std::int32_t most_minutes = 0;  ///< setting MaxPreheatMin
    };

    /// `stored_rate`: the setting LearnM0. `once_per_point`: a point that was started early is not started again.
    OptimumStart(float stored_rate, bool once_per_point);

    /// One check while a schedule point is waited for. True: the room setpoint has to be raised to the point's now.
    [[nodiscard]] bool check(const Input& input);

    /// True from an early start until the room is warm, the time of the point has passed or the setpoint was changed.
    [[nodiscard]] bool running() const { return running_; }
    /// The point that the running early start is for. Only the checks end it: without them it seems to run on.
    [[nodiscard]] std::optional<Point> running_for() const { return running_ ? started_for_ : std::nullopt; }

    /// Minutes the room needs per kelvin.
    [[nodiscard]] float minutes_per_k() const { return minutes_per_k_; }
    /// Another value of the setting LearnM0. An early start that is running goes on and still learns.
    void take_rate(float stored_rate);
    /// Back to the rate of a new thermostat. One that is running goes on and still learns.
    void forget_rate();

private:
    [[nodiscard]] bool begin(const Input& input);
    void watch(const Input& input);

    float minutes_per_k_;
    bool once_per_point_;
    bool running_ = false;
    std::int64_t started_s_ = 0;
    std::optional<Point> started_for_;  ///< the point of the last early start
    float target_c_ = 0.0F;             ///< the setpoint it was started for
    float deficit_k_ = 0.0F;            ///< at the start; 0 if this early start teaches nothing any more
    bool began_on_fallback_ = false;
    bool began_corrected_ = false;
};

}  // namespace ot3::schedule
