#pragma once

#include <cstdint>
#include <ostream>

#include "trial.h"

namespace ot3::sim {

/// The houses of a trial with one controller: a line of figures of the whole run for each. For scripts that compare
/// many controllers.
void print_houses(std::ostream& out, const Trial& trial, const Variant& variant);

struct Excerpt {
    std::int64_t from_s = 0;
    std::int64_t to_s = 0;
    std::int64_t step_s = 10;
};

/// The first house of a trial, as a table with one line per step.
void print_trace(std::ostream& out, const Trial& trial, const Variant& variant, const Excerpt& excerpt);

}  // namespace ot3::sim
