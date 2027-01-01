#pragma once

#include <cstdint>

#include "ot3/board/stm_link.h"
#include "ot3/chip_restart.h"
#include "ot3/network/readings.h"
#include "ot3/stm_messages.h"

namespace ot3::app {

/// Gives the STM32 a restart pulse when it seems to hang (docs/features/F13, part 2; when: link::ChipRestart). Belongs
/// to the main loop.
class ChipRestartPart {
public:
    explicit ChipRestartPart(const link::ChipRestartSwitches& switches)
        : is_on_(switches.if_silent || switches.if_boiler_not_heard), rule_(switches, 0) {}

    [[nodiscard]] bool is_on() const { return is_on_; }
    void on_answer(const link::OpenThermAnswer& answer) { rule_.on_answer(answer); }
    /// In every pass, after everything that has arrived was read. A pulse stops the main loop for 650 ms.
    void pass(const link::ChipRestart::PassInput& input, board::StmLink& stm);
    /// For the page System.
    [[nodiscard]] network::ChipRestartReadings readings() const;

private:
    void log_restart(link::ChipRestart::Reason reason) const;
    void log_end() const;

    bool is_on_;
    link::ChipRestart rule_;
    std::uint32_t restarts_ = 0;         // of the present loss, as it was in the last pass
    std::uint32_t first_restart_s_ = 0;  // of the present loss, as board::uptime_s()
    std::uint32_t last_restart_s_ = 0;
};

}  // namespace ot3::app
