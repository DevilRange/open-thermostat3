#pragma once

#include <string>
#include <vector>

#include "scenario.h"
#include "thermostat_port.h"

namespace ot3::sim {

struct Situation {
    std::string name;
    Scenario scenario;
};

/// The same runs with these knobs set at the start, over what each run chooses for them.
[[nodiscard]] std::vector<Situation> with_events(std::vector<Situation> list, const std::vector<Event>& at_start);

/// The situations of decision 0006, point 5, one after the other and each long enough to see its end. Random days meet
/// some of them too rarely, for example an outside value that is missing for more than four hours.
[[nodiscard]] std::vector<Situation> situations(Algorithm algorithm, int tick_ms = 250);

/// 60 days each, with coarse steps: what shows only when the counter has passed the middle of its range or has wrapped.
[[nodiscard]] std::vector<Situation> long_situations();

/// Starts shortly before the wrap of the millisecond counter, each a little later than the one before. Some faults show
/// only if a deadline falls on certain milliseconds.
[[nodiscard]] std::vector<Situation> wrap_sweep(int count);

}  // namespace ot3::sim
