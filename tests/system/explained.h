#pragma once

#include <cstdint>
#include <optional>

#include "thermostat_port.h"
#include "truth.h"

/// What two thermostats in the same room may still do differently because they remember something else: the integral of
/// the PID, or what Hybrid has learned. Everything has a direction: `left` is the original, `right` the fixed one.
namespace ot3::sim {

/// So far the flow setpoint of the right side may be above the one of the left side.
struct FlowApart {
    double lowest_k = 0.0;
    double highest_k = 0.0;
};

[[nodiscard]] double apart(float left, float right);

/// Hybrid's curve from what the thermostat says that it remembers. NaN without an outside temperature.
[[nodiscard]] double hybrid_curve(const Truth& truth, const ThermostatState& state);
/// Of the trim; it follows the curve (spec 04, 4.4, step 2). 0 without an outside temperature.
[[nodiscard]] double hybrid_gain(const Truth& truth, const ThermostatState& state);
/// Curve and trim (spec 04, 4.4). Without an outside temperature only the trim, which is enough for a difference.
[[nodiscard]] double hybrid_demand(const Truth& truth, const ThermostatState& state);

/// PID: exactly as far as integral and room are apart, or less if one of them is at a limit.
[[nodiscard]] FlowApart explained_by_integral(const Truth& truth, const ThermostatState& left,
                                              const ThermostatState& right);

/// Hybrid: at most as far as the demands are apart, computed from what each remembers (spec 04, 4.3, 4.4 and 4.10).
/// Less is possible, because the flow rises slowly and has limits. In a new burn the flow follows the water in the
/// boiler, which is `water_k` warmer on the right side.
[[nodiscard]] FlowApart explained_by_memory(const Truth& truth, const ThermostatState& left,
                                            const ThermostatState& right, double water_k);

/// Hybrid without an outside temperature regulates by the room alone. Its integral is not shown, but on both sides it
/// moves with the same room, so the flow setpoints stay as far apart as they were in the first half hour of heating.
class FallbackApart {
public:
    /// To be called in every tick.
    void update(const Truth& truth, const ThermostatState& left, const ThermostatState& right);
    /// Nothing while one side knows the outside temperature.
    [[nodiscard]] const FlowApart& explained() const { return apart_; }

private:
    FlowApart apart_;
    std::int64_t both_heat_ms_ = 0;
};

/// Hybrid computes its demand every 10 s (spec 04, 4.7), and the two sides do it at different moments. So one of them
/// can be behind by what the flow setpoint of the original has moved in this time, and by nothing else.
class StageLag {
public:
    /// To be called in every tick.
    void update(const Truth& truth, const ThermostatState& original);
    [[nodiscard]] double most_k() const { return most_k_; }

private:
    std::optional<double> before_c_;  // 10 to 20 s ago
    std::optional<double> mark_c_;    // less than 10 s ago
    std::int64_t mark_ms_ = 0;
    double most_k_ = 0.0;
};

/// PID: only the side with the higher output heats, because the other one is at its floor.
[[nodiscard]] bool floor_explains(const Truth& truth, const ThermostatState& left, const ThermostatState& right,
                                  double tolerance_k);

/// Hybrid: only one side finds it too warm outside, and the slow outside filters of both are on the matching side of
/// the limit (spec 04, 4.10, step 5).
[[nodiscard]] bool limit_explains(const Truth& truth, const ThermostatState& left, const ThermostatState& right);

/// Hybrid: only one side asks for heat, and both demands are on the matching side of the limit, target + 3 K. After a
/// rest it starts again only when the room is no more than 0.1 K too warm (spec 04, 4.10, steps 6 and 8). Without an
/// outside temperature the demand is not known here; then this holds only near the target.
[[nodiscard]] bool demand_explains(const Truth& truth, const ThermostatState& left, const ThermostatState& right);

/// Hybrid: one side pulses at low load while the other one burns on, and the load of each, from its own demand and
/// steady water, is on the matching side of the limits 0.85 and 0.9 (spec 04, 4.11).
[[nodiscard]] bool load_explains(const Truth& truth, const ThermostatState& left, const ThermostatState& right);

/// Hybrid: how fast the integral of the trim moves, in K per second. The gain follows the curve (spec 04, 4.4, step 4).
[[nodiscard]] double trim_speed(const Truth& truth, const ThermostatState& state);

/// How long Hybrid heats and pauses while it pulses (spec 04, 4.11, table), without the time until the burner lights.
struct PulseTimes {
    double on_s = 0.0;
    double off_s = 0.0;

    [[nodiscard]] double share() const { return on_s > 0.0 ? on_s / (on_s + off_s) : 0.0; }
};
[[nodiscard]] PulseTimes pulse_times(const Truth& truth, const ThermostatState& state);

}  // namespace ot3::sim
