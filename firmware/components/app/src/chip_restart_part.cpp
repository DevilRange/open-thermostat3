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
        last_restart_s_ = board::uptime_s();
        if (rule_.restarts_in_a_row() == 1) {
            first_restart_s_ = last_restart_s_;
        }
        log_restart(*reason);
    }
    restarts_ = rule_.restarts_in_a_row();
}

network::ChipRestartReadings ChipRestartPart::readings() const {
    return {
        .is_silent = rule_.chip_is_silent(),
        .count = rule_.restarts_since_start(),
        .last_s_ago = board::uptime_s() - last_restart_s_,
    };
}

void ChipRestartPart::log_restart(link::ChipRestart::Reason reason) const {
    ESP_LOGW(kTag, "%s: restart no. %lu of the STM32, no. %lu since our start",
             reason == link::ChipRestart::Reason::ChipSilent ? "it does not answer" : "the boiler is not heard",
             static_cast<unsigned long>(rule_.restarts_in_a_row()),
             static_cast<unsigned long>(rule_.restarts_since_start()));
}

void ChipRestartPart::log_end() const {
    ESP_LOGI(kTag, "the boiler answers again; %lu restarts of the STM32, the first one %lu s ago",
             static_cast<unsigned long>(restarts_), static_cast<unsigned long>(board::uptime_s() - first_restart_s_));
}

}  // namespace ot3::app
