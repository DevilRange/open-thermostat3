#pragma once

#include <cstdint>
#include <string>

#include "recorder.h"
#include "scenario.h"
#include "simulation.h"
#include "thermostat_port.h"

/// Weeks in which the Bluetooth thermometer and the outside sensor of the boiler are lost and come back several times.
/// They show what the fallback to the built-in sensor (F01) and the bridge for the boiler's value (design decision 1)
/// do to house and burner. The rules of the simulated house do not know F01, so these runs have checks of their own.
namespace ot3::sim {

struct LostValues {
    Algorithm algorithm = Algorithm::Pid;
    int days = 14;
    int house = 0;  ///< number of the house: weather, noise of the sensors and day of the winter
    double outside_c = 0.0;
    double tap_minutes = 0.0;  ///< hot water per day
    std::uint8_t burner_protection = 0;
    bool fallback = true;  ///< F01, false: as 1.0.0 by default
    bool bridge = true;    ///< of the boiler's outside value, false: as 1.0.0
    bool loses = true;     ///< false: the same weeks without any loss
};

/// A thermostat that hangs where the heating does not reach: its built-in sensor shows the same for ever. The Bluetooth
/// thermometer in the heated room is lost for a day (design decision 88).
struct OutOfReach {
    Algorithm algorithm = Algorithm::Pid;
    double builtin_c = 14.0;
    bool fallback = false;
};

[[nodiscard]] Scenario scenario_of(const LostValues& run);
/// The controller that belongs to `bridge`.
[[nodiscard]] MakeThermostat controller_of(const LostValues& run);

struct LostValuesResult {
    Summary summary;
    double lowest_air_c = 0.0;  ///< from the second day on
    double highest_air_c = 0.0;
    /// The longest time without a break in which the thermostat asked for heat although the room was more than 0.5 K
    /// above a target that had stood for 15 minutes.
    std::int64_t needless_ms = 0;
    double needless_hours = 0.0;
    int takeovers = 0;                               ///< how often the built-in sensor has begun to stand in
    std::int64_t shortest_stand_in_ms = kForeverMs;  ///< shortest time in which the built-in sensor stood in
    double stand_in_hours = 0.0;
    double missing_hours = 0.0;  ///< room more than 0.5 K below such a target, and no heat asked for
};

[[nodiscard]] LostValuesResult run(const LostValues& wanted);
/// The last hour of the loss: how warm the room gets, and how long heat is asked for (0 to 1 hour).
struct LastHour {
    double highest_air_c = 0.0;
    double heating_hours = 0.0;
};
[[nodiscard]] LastHour run(const OutOfReach& wanted);

/// One line of figures for each of the two, with a heading.
[[nodiscard]] std::string heading_of_lost_values();
[[nodiscard]] std::string line_of(const LostValues& wanted, const LostValuesResult& result);

}  // namespace ot3::sim
