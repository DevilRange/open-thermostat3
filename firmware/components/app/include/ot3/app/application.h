#pragma once

#include "ot3/chip_restart.h"
#include "ot3/deviations.h"
#include "ot3/screen/corrections.h"

namespace ot3::app {

/// Which faults of the original are corrected. Others than the usual ones are for the comparison with the original.
struct Variant {
    screen::Corrections screen;
    Deviations room = firmware_deviations();  ///< only for the sensors, not for the control of the boiler
    /// Restart pulse for the STM32 (F13, part 2): only for one that is silent itself, not for a boiler that is off.
    link::ChipRestartSwitches chip_restart = {.if_silent = true, .if_boiler_not_heard = false};
};

/// Starts everything in the order of the original and then runs the main loop. To be called by the task `main`.
[[noreturn]] void run_application(const Variant& variant = {});

}  // namespace ot3::app
