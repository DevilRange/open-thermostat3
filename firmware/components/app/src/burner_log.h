#pragma once

#include <cstdint>

#include "boiler_part.h"
#include "ot3/burner_report.h"
#include "ot3/screen/line_text.h"

namespace ot3::app {

/// One line for the serial console when burner protection (F05) begins to hold heating back, one when that is over and
/// one when it leaves heating alone for a day because the room cools too fast. Texts:
/// docs/features/F05-burner-protection.md, "Log". It sees the pauses of the report, so it tells of the same ones as
/// page, screen and MQTT.
class BurnerLog {
public:
    /// With every new copy of the report. `too_cool_k`: the room target less the room, both as the control works with
    /// them. Empty if there is nothing to tell.
    [[nodiscard]] screen::LineText follow(const control::BurnerReport& report, float too_cool_k);

    /// Reads the report anew and writes the line about it to the console.
    void pass(const BoilerPart& boiler, control::BurnerReport& report);

private:
    bool is_paused_ = false;
    std::uint32_t pause_start_s_ = 0;
    std::uint32_t aside_until_s_ = 0;  // of the day aside that was told; 0 = none
};

}  // namespace ot3::app
