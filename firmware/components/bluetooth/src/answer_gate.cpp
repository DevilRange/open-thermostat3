#include "answer_gate.h"

#include <cstddef>
#include <optional>

#include "ot3/elapsed.h"

namespace ot3::bluetooth {
namespace {

// Bluetooth Core Specification 5.4, volume 4, part E: 7.7.14 and 7.7.15. Kind and length come first.
constexpr std::uint8_t kCommandComplete = 0x0E;
constexpr std::uint8_t kCommandStatus = 0x0F;
constexpr std::size_t kCommandInComplete = 3;
constexpr std::size_t kCommandInStatus = 4;
// 7.3.40: the radio answers it only if it is wrong, and NimBLE does not wait.
constexpr std::uint16_t kCompletedPackets = 0x0C35;

/// Empty if the event is no answer. 0 is none either: the radio only says how many commands it takes.
std::optional<std::uint16_t> answered_command(std::span<const std::uint8_t> event) {
    if (event.empty() || (event[0] != kCommandComplete && event[0] != kCommandStatus)) {
        return std::nullopt;
    }
    const std::size_t place = event[0] == kCommandComplete ? kCommandInComplete : kCommandInStatus;
    if (event.size() < place + 2) {
        return std::nullopt;  // NimBLE refuses it
    }
    const auto command = static_cast<std::uint16_t>(event[place] + (256U * event[place + 1]));
    return command == 0 ? std::nullopt : std::optional(command);
}

}  // namespace

void AnswerGate::sent(std::uint16_t command, std::uint32_t now_ms) {
    open_ = kNone;  // first, or a late answer to the last command would pass with the new time
    sent_ms_ = now_ms;
    open_ = command == kCompletedPackets ? kNone : command;
}

void AnswerGate::not_sent() {
    open_ = kNone;
}

bool AnswerGate::lets_through(std::span<const std::uint8_t> event, std::uint32_t now_ms) {
    const std::optional<std::uint16_t> command = answered_command(event);
    if (!command) {
        return true;
    }
    std::uint32_t expected = *command;
    return stamp_age_ms(now_ms, sent_ms_) < kLongestMs && open_.compare_exchange_strong(expected, kNone);
}

}  // namespace ot3::bluetooth
