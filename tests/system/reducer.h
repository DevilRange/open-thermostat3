#pragma once

#include <cstddef>
#include <functional>

#include "scenario.h"
#include "simulation.h"

namespace ot3::sim {

/// True if the scenario still shows the failure that is being looked for.
using StillFails = std::function<bool(const Scenario&)>;

struct ReducedScenario {
    Scenario scenario;
    std::size_t runs = 0;  ///< tried
};

/// Makes a failing scenario shorter: ends it soon after the failure, leaves out events and settings, and moves the
/// rest closer together, as long as it still fails. Ends when nothing more can go, or after `most_runs` tries.
[[nodiscard]] ReducedScenario reduce(const Scenario& failing, const StillFails& still_fails, std::size_t most_runs);

/// The usual question: does this thermostat still break this rule?
[[nodiscard]] StillFails breaks_rule(const MakeThermostat& make, Rule rule);

}  // namespace ot3::sim
