#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace ot3::link {

/// A frame of the STM32 without its checksum. The payload lives in the receiver and is valid until its next push().
struct ReceivedFrame {
    std::uint8_t id = 0;
    std::span<const std::uint8_t> payload;
};

/// Finds frames in the byte stream of the UART (spec 02, 4.3). Takes any bytes; whatever is not a frame is dropped.
class FrameReceiver {
public:
    /// Longest frame that is accepted, counted in nibbles between start and stop byte. A longer one is dropped.
    static constexpr std::size_t kMaxNibbles = 64;

    /// Takes one byte. Returns a frame when this byte completed one.
    [[nodiscard]] std::optional<ReceivedFrame> push(std::uint8_t byte);

private:
    enum class State : std::uint8_t { Waiting, InFrame, InStream };

    void append(std::uint8_t nibble);
    [[nodiscard]] std::optional<ReceivedFrame> finish();

    std::array<std::uint8_t, kMaxNibbles / 2> bytes_{};
    std::size_t nibble_count_ = 0;
    State state_ = State::Waiting;
};

}  // namespace ot3::link
