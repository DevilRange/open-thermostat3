#include "uart_frame.h"

namespace ot3::sim {

namespace {

constexpr std::uint8_t kStart = 0xA0;
constexpr std::uint8_t kStop = 0x60;
constexpr std::uint8_t kLargestNibble = 0x0F;
constexpr std::size_t kIdNibbles = 2;
constexpr std::size_t kChecksumNibbles = 4;

void append_byte(std::vector<std::uint8_t>& stream, std::uint8_t byte) {
    stream.push_back(static_cast<std::uint8_t>(byte >> 4U));
    stream.push_back(byte & kLargestNibble);
}

std::uint8_t byte_at(const std::vector<std::uint8_t>& nibbles, std::size_t position) {
    return static_cast<std::uint8_t>(nibbles[position] << 4U | nibbles[position + 1]);
}

}  // namespace

void append_frame(std::vector<std::uint8_t>& stream, std::uint8_t id, std::span<const std::uint8_t> payload) {
    stream.push_back(kStart);
    append_byte(stream, id);
    for (const std::uint8_t byte : payload) {
        append_byte(stream, byte);
    }
    stream.insert(stream.end(), kChecksumNibbles, 0);  // never checked by either side
    stream.push_back(kStop);
}

std::array<std::uint8_t, 4> little_endian(std::uint32_t value) {
    return {static_cast<std::uint8_t>(value & 0xFFU), static_cast<std::uint8_t>(value >> 8U & 0xFFU),
            static_cast<std::uint8_t>(value >> 16U & 0xFFU), static_cast<std::uint8_t>(value >> 24U)};
}

std::uint32_t from_little_endian(std::span<const std::uint8_t, 4> data) {
    return static_cast<std::uint32_t>(data[0]) | static_cast<std::uint32_t>(data[1]) << 8U |
           static_cast<std::uint32_t>(data[2]) << 16U | static_cast<std::uint32_t>(data[3]) << 24U;
}

std::optional<UartFrame> FrameReader::push(std::uint8_t byte) {
    if (!inside_) {
        inside_ = byte == kStart;
        nibbles_.clear();
        return std::nullopt;
    }
    if (byte <= kLargestNibble && nibbles_.size() < kMaxNibbles) {
        nibbles_.push_back(byte);
        return std::nullopt;
    }
    inside_ = false;
    if (byte != kStop || nibbles_.size() % 2 != 0 || nibbles_.size() < kIdNibbles + kChecksumNibbles) {
        return std::nullopt;
    }
    UartFrame frame{.id = byte_at(nibbles_, 0), .payload = {}};
    for (std::size_t i = kIdNibbles; i + kChecksumNibbles < nibbles_.size(); i += 2) {
        frame.payload.push_back(byte_at(nibbles_, i));
    }
    return frame;
}

}  // namespace ot3::sim
