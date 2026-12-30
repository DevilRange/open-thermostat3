#pragma once

#include <cstdint>

#include "thermostat_port.h"

namespace ot3::sim {

/// Local time in central Europe: UTC + 1 h, in summer + 2 h, from the last Sunday in March to the last Sunday in
/// October, both at 01:00 UTC.
[[nodiscard]] WallClock central_european_time(std::int64_t unix_s);

/// Unix time of 00:00 UTC on a day, for writing scenarios.
[[nodiscard]] std::int64_t utc_midnight(int year, int month, int day);

}  // namespace ot3::sim
