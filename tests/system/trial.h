#pragma once

#include <string>
#include <vector>

#include "scenario.h"
#include "simulation.h"

namespace ot3::sim {

/// One side of a trial: a controller and what is set differently.
struct Variant {
    std::string name;
    MakeThermostat make;
    std::vector<Event> changes;
};

struct Trial {
    std::vector<Event> common;  ///< set for both sides, on top of the usual household
    int days = 14;
    int households = 8;  ///< each with its own weather, sensor noise and days of the winter
    int first = 0;       ///< number of the first one; other numbers are other houses
    int jobs = 1;
};

/// Results of one side, one entry per household. Entry n of both sides had the same house and the same weather.
struct TrialSide {
    std::string name;
    std::vector<Summary> households;
    std::vector<Violation> violations;
};

/// House `number` (from 0) of a trial, for a closer look.
[[nodiscard]] Scenario house_of(const Trial& trial, const Variant& variant, int number);

[[nodiscard]] TrialSide run_side(const Trial& trial, const Variant& variant);

/// The numbers of both sides per day, and the difference with its standard error over the households. A difference
/// smaller than about twice that error may be chance.
[[nodiscard]] std::string table_of(const TrialSide& a, const TrialSide& b);

}  // namespace ot3::sim
