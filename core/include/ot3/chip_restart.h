#pragma once

#include <cstdint>
#include <optional>

#include "ot3/stm_messages.h"

namespace ot3::link {

/// F13, design decision 60: both stay off until the bench tests have shown that the pulse always brings the STM32 back.
/// Off = as the original, which never restarts it.
struct ChipRestartSwitches {
    bool if_silent = false;            ///< the STM32 says nothing about our words any more
    bool if_boiler_not_heard = false;  ///< it reports that no answer comes, for too long
};

/// Decides when the STM32 gets a pulse on its reset line because it seems to hang (docs/features/F13). Belongs to the
/// main loop, which reads the UART: on_answer() for everything that was read, then pass().
class ChipRestart {
public:
    enum class Reason : std::uint8_t { ChipSilent, BoilerNotHeard };

    struct PassInput {
        std::uint32_t now_ms;
        std::uint32_t words_sent;  ///< from the OpenTherm task: ExchangeStatistics::sent, its lower 32 bits
        bool updating;             ///< the program of the STM32 or our own is being replaced
    };

    ChipRestart(const ChipRestartSwitches& switches, std::uint32_t now_ms)
        : switches_(switches), last_pass_ms_(now_ms) {}

    void on_answer(const OpenThermAnswer& answer);
    /// In each pass of the main loop. With a result a pulse is due: the caller gives it and calls on_restarted(). If it
    /// cannot give it now, it does nothing, and the pulse stays due.
    [[nodiscard]] std::optional<Reason> pass(const PassInput& input);
    void on_restarted();

    /// "The boiler chip does not answer", for the web page. Never with `if_silent` off.
    [[nodiscard]] bool chip_is_silent() const { return chip_is_silent_; }
    /// Pulses since the link worked for the last time. It works again when the boiler answers and the last pulse was an
    /// hour ago.
    [[nodiscard]] std::uint32_t restarts_in_a_row() const { return in_a_row_; }
    [[nodiscard]] std::uint32_t restarts_since_start() const { return since_start_; }

private:
    void measure_silence(const PassInput& input, std::uint32_t passed_ms);
    [[nodiscard]] bool may_restart_again() const;

    ChipRestartSwitches switches_;
    std::uint32_t last_pass_ms_;
    std::uint32_t chip_silent_ms_ = 0;
    std::uint32_t boiler_silent_ms_ = 0;  ///< counts only while the STM32 reports
    std::uint32_t words_at_report_ = 0;   ///< `words_sent` when the STM32 was heard last
    std::uint32_t since_restart_ms_ = 0;
    std::uint32_t in_a_row_ = 0;
    std::uint32_t since_start_ = 0;
    bool has_reported_ = false;  ///< since the last pass
    bool chip_is_silent_ = false;
};

}  // namespace ot3::link
