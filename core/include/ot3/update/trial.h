#pragma once

#include <cstdint>

#include "ot3/update/update_record.h"

namespace ot3::update {

/// What the parts of the firmware say about themselves, once a second during a trial.
struct Health {
    std::uint32_t control_passes;  ///< goes on with every pass of the control
    bool is_storage_working;       ///< the settings are open
    bool has_stm32_answered;       ///< since the start
    bool has_network;              ///< a Wi-Fi network is stored
    bool is_connected;             ///< connected to it, with an address
    bool is_hotspot_up;            ///< counts instead if no network is stored
    bool is_web_answering;         ///< the web server has answered a request that the firmware sent to it
    Partners answering;            ///< now, with a value that counts
    /// The page says so of them. A sensor whose first value has not come yet, but is not late either, does not answer
    /// and is not missing.
    Partners missing;
};

[[nodiscard]] constexpr Answered answered(const Health& health) {
    return {.stm32 = health.has_stm32_answered, .partners = health.answering};
}

enum class Verdict : std::uint8_t { Wait, Confirm, Return };

/// The trial of a new version (F08, section 5). Its time starts with the first pass of the control.
class Trial {
public:
    static constexpr std::uint32_t kFirstChecksMs = 60'000;
    static constexpr std::uint32_t kLimitMs = 600'000;
    static constexpr std::uint32_t kControlStartMs = 60'000;   ///< so long the first pass may take
    static constexpr std::uint32_t kControlSilentMs = 10'000;  ///< a control without a pass for so long is stuck

    Trial(std::uint32_t now_ms, bool needs_stm32) : needs_stm32_(needs_stm32), begin_ms_(now_ms), pass_ms_(now_ms) {}

    /// Once a second, until the answer is not Wait.
    [[nodiscard]] Verdict judge(std::uint32_t now_ms, const Health& health);
    /// Why the last answer was Return.
    [[nodiscard]] ReturnReason reason() const { return reason_; }
    /// Until the version is removed at the latest; at least 1.
    [[nodiscard]] std::uint32_t seconds_left(std::uint32_t now_ms) const;

private:
    [[nodiscard]] Verdict leave(ReturnReason why);
    [[nodiscard]] bool is_control_running(std::uint32_t now_ms, std::uint32_t passes);

    bool needs_stm32_;
    bool has_begun_ = false;  ///< the control has made a pass
    std::uint32_t begin_ms_;  ///< the first pass; before it, the start
    std::uint32_t pass_ms_;   ///< the last pass
    std::uint32_t passes_ = 0;
    ReturnReason reason_ = ReturnReason::None;
};

}  // namespace ot3::update
