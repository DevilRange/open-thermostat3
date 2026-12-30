#include "kept_integral.h"

#include <esp_attr.h>

#include <bit>

namespace ot3::app {
namespace {

constexpr std::uint32_t kOurs = 0x4F543302;  ///< "OT3" and the number of this layout; 1 is that of EarlyCrashes

std::uint32_t seal_of(std::uint32_t value) {
    constexpr int kTurn = 11;
    return ~(std::rotl(kOurs, kTurn) ^ value);
}

}  // namespace

KeptIntegral::Memory& KeptIntegral::memory() {
    RTC_NOINIT_ATTR static Memory memory;
    return memory;
}

void KeptIntegral::start(control::RestartCause cause) {
    write(control::integral_after_start(cause, read()));
    has_started_ = true;
}

float KeptIntegral::read() {
    const Memory& kept = memory();
    const bool is_ours = kept.mark == kOurs && kept.seal == seal_of(kept.value);
    return is_ours ? std::bit_cast<float>(kept.value) : 0.0F;
}

void KeptIntegral::write(float value) {
    const auto bits = std::bit_cast<std::uint32_t>(value);
    memory() = {.value = bits, .mark = kOurs, .seal = seal_of(bits)};
}

}  // namespace ot3::app
