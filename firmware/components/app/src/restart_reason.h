#pragma once

#include <esp_system.h>

#include <string_view>

#include "ot3/integral_store.h"

/// Why the unit has restarted, if nobody wanted it: for the log and the page System. The original tells nothing.
namespace ot3::app::restart_reason {

/// Once, at the start. After a crash it reads the report that ESP-IDF has left in the flash. If this crash has left
/// none, that is the report of an earlier one, perhaps of the vendor's version.
void read(esp_reset_reason_t reason);

/// What decides whether the copy of the integral still holds.
[[nodiscard]] control::RestartCause for_control(esp_reset_reason_t reason);

/// Empty: power on or a restart that somebody wanted.
[[nodiscard]] std::string_view text();

}  // namespace ot3::app::restart_reason
