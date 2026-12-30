#pragma once

#include <optional>

#include "recent_range.h"
#include "thermostat_port.h"
#include "truth.h"

namespace ot3::sim {

/// What the output may be in mode heat with a good room sensor.
struct FlowBounds {
    bool may_rest = true;
    bool may_heat = true;
    double lowest_c = kIdleFlowC;         ///< while it heats
    double highest_c = 0.0;               ///< while it heats
    double least_share = 1.0;             ///< Hybrid: of the time in a cold room, because it pulses at low load
    double lowest_demand_c = kIdleFlowC;  ///< Hybrid: before all limits
};

/// Runs beside the thermostat and works out from the specs which output is possible, without knowing its memory: the
/// room filter is replaced by the lowest and highest room value of its settling time, the integral of the PID by the
/// lowest and highest value that it can have by now (spec 01, 4.5 to 4.8).
class BoundsModel {
public:
    /// To be called in every tick. Empty while nothing definite can be said.
    [[nodiscard]] std::optional<FlowBounds> update(const Truth& truth);

private:
    static constexpr double kMostTrimK = 8.0;

    struct Span {
        double lowest = 0.0;
        double highest = 0.0;
    };

    void remember_outside(const Truth& truth);
    [[nodiscard]] bool may_be_restored(const Truth& truth);
    [[nodiscard]] FlowBounds pid(const Truth& truth, const Span& error_k);
    [[nodiscard]] static FlowBounds band(const Truth& truth, const Span& error_k, const Span& wanted_c);
    [[nodiscard]] static FlowBounds curve(const Truth& truth, const Span& error_k);
    [[nodiscard]] FlowBounds hybrid(const Truth& truth, const Span& error_k);
    [[nodiscard]] double lowest_hybrid_demand(const Truth& truth, const Span& error_k);
    void follow_trim(const Truth& truth, const Span& error_k, double gain);

    std::optional<Span> integral_;
    std::int64_t connected_ms_ = -1;      // first time with network since the start
    RecentRange outside_;                 // as Hybrid's filter of 2 h may still remember it
    double lowest_trim_k_ = -kMostTrimK;  // that the integral of Hybrid's trim can have by now
};

/// The longest time for so many rounds of the slow IDs with this boiler.
[[nodiscard]] std::int64_t slow_rounds_ms(const Truth& truth, int rounds);

/// Of the PID: the user's, but 5 K below the highest flow setpoint and never below 10.
[[nodiscard]] double pid_floor(const Truth& truth, double highest_flow_c);

/// The user's or the boiler's limits have been told to the thermostat, and an old limit that it had written itself has
/// gone.
[[nodiscard]] bool limits_are_settled(const Truth& truth);

/// The highest flow at the design temperature that Hybrid learns or that the reach assist may raise it to (spec 04,
/// 4.13, "Limits": a gas boiler, no `emitterCap`).
inline constexpr double kHighestDesignC = 85.0;

/// The flow curve of Hybrid with the default settings (spec 04, 4.3). NaN if the outside is unknown.
[[nodiscard]] double hybrid_curve_flow(double target_c, double design_flow_c, double outside_c);

/// Gain of the trim, for a curve that is `lift_k` above the target (spec 04, 4.4, step 2).
[[nodiscard]] double hybrid_trim_gain(double lift_k);

}  // namespace ot3::sim
