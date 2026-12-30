#pragma once

#include <functional>
#include <string>
#include <vector>

#include "simulation.h"
#include "situations.h"

namespace ot3::sim {

struct Failure {
    Situation situation;
    std::vector<Violation> violations;
    std::string last_minutes;
};

/// Runs `count` situations on `jobs` threads. Returns those that broke a rule, in the order of their numbers.
[[nodiscard]] std::vector<Failure> check_all(int count, const std::function<Situation(int)>& nth,
                                             const MakeThermostat& make, int jobs);

/// The same for a list.
[[nodiscard]] std::vector<Failure> check_all(const std::vector<Situation>& list, const MakeThermostat& make, int jobs);

[[nodiscard]] std::string text_of(const std::vector<Failure>& failures);

/// Calls `work` with 0 to count - 1, spread over `jobs` threads.
void in_parallel(int count, int jobs, const std::function<void(int)>& work);

}  // namespace ot3::sim
