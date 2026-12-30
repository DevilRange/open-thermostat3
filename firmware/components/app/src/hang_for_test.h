#pragma once

#include <freertos/FreeRTOS.h>

namespace ot3::app {

// For bench test B19: a display task that never returns, so that the watchdog of the chip has to restart the unit. Only
// in the build `hanging-display` of firmware/build.sh; in every other one these functions do nothing. After power-on
// the task hangs on core 0, after a wanted restart on core 1, and after the restart by the watchdog not at all.

[[nodiscard]] BaseType_t core_for_test(BaseType_t usual);
void hang_for_test();

}  // namespace ot3::app
