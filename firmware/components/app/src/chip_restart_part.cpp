#include "chip_restart_part.h"

#include <esp_log.h>

#include "ot3/board/time.h"

namespace ot3::app {
namespace {

constexpr const char* kTag = "stm32";

}  // namespace

void ChipRestartPart::pass(const link::ChipRestart::PassInput& input, board::StmLink& stm) {
    if (!is_on_) {
        return;
    }
    const auto reason = rule_.pass(input);
    if (rule_.restarts_in_a_row() < restarts_) {
        log_end();
    }
    if (reason && stm.restart_program()) {
        rule_.on_restarted();
        log_restart(*reason);
    }
    restarts_ = rule_.restarts_in_a_row();
}

/// Only the first three of a loss: one per hour would push its beginning out of the log.
void ChipRestartPart::log_restart(link::ChipRestart::Reason reason) {
    constexpr std::uint32_t kMostLogged = 3;
    const std::uint32_t number = rule_.restarts_in_a_row();
    if (number == 1) {
        first_restart_s_ = board::uptime_s();
    }
    if (number <= kMostLogged) {
        ESP_LOGW(kTag, "%s: restart no. %lu of the STM32",
                 reason == link::ChipRestart::Reason::ChipSilent ? "it does not answer" : "the boiler is not heard",
                 static_cast<unsigned long>(number));
    }
}

void ChipRestartPart::log_end() const {
    ESP_LOGI(kTag, "the boiler answers again; %lu restarts of the STM32, the first one %lu s ago",
             static_cast<unsigned long>(restarts_), static_cast<unsigned long>(board::uptime_s() - first_restart_s_));
}

}  // namespace ot3::app
