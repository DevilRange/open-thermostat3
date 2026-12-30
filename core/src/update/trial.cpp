#include "ot3/update/trial.h"

#include "ot3/elapsed.h"

namespace ot3::update {

namespace {

/// The part that may take up to ten minutes: can the owner reach the thermostat?
[[nodiscard]] ReturnReason unreachable_because(const Health& health) {
    const bool is_in_the_air = health.has_network ? health.is_connected : health.is_hotspot_up;
    if (!is_in_the_air) {
        return ReturnReason::Wifi;
    }
    return health.is_web_answering ? ReturnReason::None : ReturnReason::Web;
}

}  // namespace

Verdict Trial::leave(ReturnReason why) {
    reason_ = why;
    return Verdict::Return;
}

bool Trial::is_control_running(std::uint32_t now_ms, std::uint32_t passes) {
    if (passes != passes_) {
        if (!has_begun_) {
            has_begun_ = true;
            begin_ms_ = now_ms;
        }
        passes_ = passes;
        pass_ms_ = now_ms;
    }
    return !has_elapsed(now_ms, pass_ms_, has_begun_ ? kControlSilentMs : kControlStartMs);
}

Verdict Trial::judge(std::uint32_t now_ms, const Health& health) {
    if (!is_control_running(now_ms, health.control_passes)) {
        return leave(ReturnReason::Crash);
    }
    if (!has_begun_ || !has_elapsed(now_ms, begin_ms_, kFirstChecksMs)) {
        return Verdict::Wait;
    }
    if (!health.is_storage_working) {
        return leave(ReturnReason::Settings);
    }
    if (needs_stm32_ && !health.has_stm32_answered) {
        return leave(ReturnReason::Stm32);
    }
    const ReturnReason unreachable = unreachable_because(health);
    if (unreachable == ReturnReason::None) {
        return Verdict::Confirm;
    }
    return has_elapsed(now_ms, begin_ms_, kLimitMs) ? leave(unreachable) : Verdict::Wait;
}

std::uint32_t Trial::seconds_left(std::uint32_t now_ms) const {
    constexpr std::uint32_t kSecondMs = 1000;
    const std::uint32_t gone_ms = has_begun_ ? elapsed_ms(now_ms, begin_ms_) : 0;
    return gone_ms + kSecondMs < kLimitMs ? (kLimitMs - gone_ms) / kSecondMs : 1;
}

}  // namespace ot3::update
