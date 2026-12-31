#pragma once

#include <cstdint>

#include "rules.h"
#include "truth.h"

namespace ot3::sim {

/// What the specs demand of the output in the present situation, whatever the algorithm has in its memory. In most
/// situations nothing definite: then the slower rules (cold room, warm room) watch.
struct Expectation {
    enum class Kind : std::uint8_t { Nothing, NoHeating, FixedFlow };
    Kind kind = Kind::Nothing;
    Rule rule = Rule::OffNeverHeats;  ///< that is broken if it is not so
    double flow_c = kIdleFlowC;       ///< for FixedFlow, within all limits
    std::int64_t grace_ms = 0;        ///< the thermostat may need so long to get there

    friend bool operator==(const Expectation&, const Expectation&) = default;
};

/// Order of the rules: spec 01, 4.7 and 8.4.
[[nodiscard]] Expectation expected_output(const Truth& truth);

/// The flow setpoint for a request, after the limits of spec 01, 4.8. A request of 10 or less is lifted to CH min as
/// well (design decision 40): "off" is a decision and never comes here. 10 as the result means that nothing heats.
[[nodiscard]] double limited_flow(double wanted_c, const Truth& truth);

/// The straight line of the heating curve.
[[nodiscard]] double curve_flow(const UserSettings& settings, double outside_c);

/// The factor of the room filter as the control uses it: outside of 0 to 1 the default counts (B85).
[[nodiscard]] double room_filter_factor(const UserSettings& settings);

/// True if the chosen source is the boiler's own outside sensor.
[[nodiscard]] bool uses_boiler_outside(const UserSettings& settings);
/// The same, and no value of the boiler is there that the curve could go on with: it is off. With every other source
/// it goes on with a substitute (spec 01, 8.4, and design decision 1).
[[nodiscard]] bool waits_for_boiler_outside(const Truth& truth);
/// The same, or the vendor's weather service: ours takes the boiler's value for it, and heats on without one.
[[nodiscard]] bool counts_boiler_outside(const UserSettings& settings);

/// How long the curve goes on with the last outside value (spec 01, 8.5).
inline constexpr std::int64_t kCurveHoldMs = 4 * kHourMs;
/// The outside value that it uses after that.
inline constexpr double kCurveSubstituteC = 0.0;

}  // namespace ot3::sim
