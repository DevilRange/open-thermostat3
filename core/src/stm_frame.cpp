#include "ot3/stm_frame.h"

namespace ot3::link {

namespace {

constexpr unsigned kNibbleBits = 4;
constexpr std::uint8_t kNibbleMask = 0x0F;
constexpr unsigned kByteBits = 8;
constexpr std::uint32_t kByteMask = 0xFF;

}  // namespace

OutgoingFrame::OutgoingFrame(StmMessageId id, std::span<const std::uint8_t> payload) {
    append(kFrameStart);
    append_nibbles(static_cast<std::uint8_t>(id));
    for (const std::uint8_t byte : payload) {
        append_nibbles(byte);
    }
    for (std::size_t i = 0; i < kChecksumBytes; ++i) {
        append_nibbles(0);
    }
    append(kFrameStop);
}

void OutgoingFrame::append(std::uint8_t byte) {
    const std::span<std::uint8_t> buffer(bytes_);
    buffer[size_] = byte;
    ++size_;
}

void OutgoingFrame::append_nibbles(std::uint8_t byte) {
    append(static_cast<std::uint8_t>(byte >> kNibbleBits));
    append(byte & kNibbleMask);
}

OutgoingFrame encode_status_request() {
    constexpr std::array<std::uint8_t, 1> kPayload = {0};
    return {StmMessageId::StatusRequest, kPayload};
}

OutgoingFrame encode_opentherm_request(std::uint32_t word) {
    std::array<std::uint8_t, sizeof(word)> payload{};
    for (std::uint8_t& byte : payload) {  // little-endian
        byte = static_cast<std::uint8_t>(word & kByteMask);
        word >>= kByteBits;
    }
    return {StmMessageId::OpenThermRequest, payload};
}

}  // namespace ot3::link
