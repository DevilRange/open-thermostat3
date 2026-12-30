#pragma once

#include <esp_err.h>

#include <source_location>

namespace ot3::board {

/// For calls that only fail if the firmware itself is wrong or the memory has run out: logs the place and restarts.
void require(esp_err_t result, std::source_location where = std::source_location::current());

}  // namespace ot3::board
