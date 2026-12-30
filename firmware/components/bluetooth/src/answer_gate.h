#pragma once

#include <atomic>
#include <cstdint>
#include <span>

namespace ot3::bluetooth {

/// Keeps from NimBLE the answers of the radio that it does not wait for. Dropped is an answer to any other command than
/// the one that NimBLE has sent last, a second one to that command, and one that comes 1.9 s after it or later. What
/// NimBLE waits for is the first answer to its last command, for 2 s; so of the wanted ones only those of the last
/// 0.1 s are lost, and NimBLE takes them for a silent radio and starts it anew, as it does after 2 s anyway.
///
/// Without this, ESP-IDF 5.5 takes such an answer for that of its next command: from then on every command gets the
/// answer of the one before, or NimBLE reads an answer that is gone, and the unit
/// restarts. Espressif has repaired it in the NimBLE of its versions after 5.5; there this class can go.
class AnswerGate {
public:
    /// NimBLE sends one command at a time. Called just before, because the answer can be faster than the way back.
    void sent(std::uint16_t command, std::uint32_t now_ms);
    /// The command has not reached the radio.
    void not_sent();
    /// `event` as it comes from the radio. Everything passes that is not the answer to a command. May be called by
    /// another task than the one that sends.
    [[nodiscard]] bool lets_through(std::span<const std::uint8_t> event, std::uint32_t now_ms);

    /// Less than NimBLE's 2 s, so that it surely still waits when an answer has passed.
    static constexpr std::uint32_t kLongestMs = 1'900;

private:
    static constexpr std::uint32_t kNone = 0;
    std::atomic<std::uint32_t> open_ = kNone;  // the command without an answer
    std::atomic<std::uint32_t> sent_ms_ = 0;
};

}  // namespace ot3::bluetooth
