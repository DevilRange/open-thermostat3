#include "ot3/stm_receiver.h"

#include "ot3/stm_frame.h"

namespace ot3::link {

namespace {

constexpr std::uint8_t kLargestNibble = 0x0F;
constexpr unsigned kNibbleBits = 4;
constexpr std::size_t kMinNibbles = (2 * (1 + kChecksumBytes)) + 2;  // ID, checksum and at least one byte of payload

}  // namespace

std::optional<ReceivedFrame> FrameReceiver::push(std::uint8_t byte) {
    if (state_ == State::Waiting) {
        if (byte == kFrameStart) {
            state_ = State::InFrame;
            nibble_count_ = 0;
        }
        return std::nullopt;
    }
    if (byte == kFrameStop) {
        return finish();
    }
    if (byte == kFrameStart && nibble_count_ == 0) {
        return std::nullopt;
    }
    if (byte > kLargestNibble || nibble_count_ == kMaxNibbles) {
        // A start byte here does not start a new frame: the original waits for the next one (spec 02, 4.3).
        state_ = State::Waiting;
        return std::nullopt;
    }
    append(byte);
    return std::nullopt;
}

void FrameReceiver::append(std::uint8_t nibble) {
    std::uint8_t& byte = std::span(bytes_)[nibble_count_ / 2];
    const bool is_high = nibble_count_ % 2 == 0;
    byte = is_high ? static_cast<std::uint8_t>(nibble << kNibbleBits) : static_cast<std::uint8_t>(byte | nibble);
    ++nibble_count_;
    if (nibble_count_ != 2) {
        return;
    }
    if (state_ == State::InStream) {
        nibble_count_ = 0;  // nobody uses streams
    } else if (bytes_.front() == static_cast<std::uint8_t>(StmMessageId::StreamStart)) {
        state_ = State::InStream;
        nibble_count_ = 0;
    }
}

std::optional<ReceivedFrame> FrameReceiver::finish() {
    const bool is_frame = state_ == State::InFrame && nibble_count_ % 2 == 0 && nibble_count_ >= kMinNibbles;
    state_ = State::Waiting;
    if (!is_frame) {
        return std::nullopt;
    }
    const std::size_t payload_size = (nibble_count_ / 2) - 1 - kChecksumBytes;
    return ReceivedFrame{
        .id = bytes_.front(),
        .payload = std::span<const std::uint8_t>(bytes_).subspan(1, payload_size),
    };
}

}  // namespace ot3::link
