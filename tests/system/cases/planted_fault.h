#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "comparison.h"
#include "tampered.h"

/// Faults planted behind the core with one fix on, for the tests of the comparison.
namespace ot3::sim {

using Change = std::function<void(const Moment&, ThermostatState&)>;

struct Planted {
    std::string bug;
    std::string fault;
    Scenario scenario;
    std::int64_t from_ms = 0;
    Change change;
    bool by_rule = false;    ///< a rule finds it, not the comparison
    std::string known = {};  ///< the number of the only fault of the original that breaks rules here
};

/// A room at 17 degrees with 3 degrees of frost outside.
[[nodiscard]] Scenario cold_house(double hours, Algorithm algorithm);

/// Colder with a negative number. While it does not heat, nothing changes.
[[nodiscard]] Change hotter_by(float kelvin);

void rest(ThermostatState& state);

/// No heating in the first `pause` of every `period` minutes.
[[nodiscard]] Change pauses(int pause, int period);

/// Every fault has to be found, and the same fix in the same scenario has to be clean without it.
void check_found(const std::vector<Planted>& list);

}  // namespace ot3::sim
