#include "ot3/ot_frame.h"

#include <bit>
#include <cmath>

namespace ot3::link {

namespace {

constexpr unsigned kParityShift = 31;
constexpr unsigned kTypeShift = 28;
constexpr unsigned kIdShift = 16;
constexpr unsigned kByteShift = 8;
constexpr std::uint32_t kTypeMask = 0x7;
constexpr std::uint32_t kByteMask = 0xFF;
constexpr std::uint32_t kDataMask = 0xFFFF;

constexpr float kF88PerUnit = 256.0F;
constexpr float kInt32Limit = 2147483648.0F;
constexpr std::uint16_t kF88OfNoNumber = 0xFFFF;

}  // namespace

std::uint32_t build_request(MessageType type, std::uint8_t data_id, std::uint16_t data) {
    const std::uint32_t type_bits = type == MessageType::WriteData ? 1 : 0;
    const std::uint32_t word = (type_bits << kTypeShift) | (std::uint32_t{data_id} << kIdShift) | data;
    const std::uint32_t parity = has_good_parity(word) ? 0 : 1;
    return word | (parity << kParityShift);
}

Frame parse_word(std::uint32_t word) {
    return {
        .type = static_cast<MessageType>((word >> kTypeShift) & kTypeMask),
        .data_id = static_cast<std::uint8_t>((word >> kIdShift) & kByteMask),
        .data = static_cast<std::uint16_t>(word & kDataMask),
    };
}

bool has_good_parity(std::uint32_t word) {
    return std::popcount(word) % 2 == 0;
}

bool is_acknowledge(MessageType type) {
    return type == MessageType::ReadAck || type == MessageType::WriteAck;
}

std::uint8_t high_byte(std::uint16_t data) {
    return static_cast<std::uint8_t>(data >> kByteShift);
}

std::uint8_t low_byte(std::uint16_t data) {
    return static_cast<std::uint8_t>(data & kByteMask);
}

std::uint16_t from_high_byte(std::uint8_t high) {
    return static_cast<std::uint16_t>(high << kByteShift);
}

std::uint16_t to_f88(float value) {
    const float rounded = std::round(value * kF88PerUnit);  // times a power of two: exact
    if (!(rounded < kInt32Limit)) {                         // written so that NaN takes this branch
        return kF88OfNoNumber;
    }
    if (rounded <= -kInt32Limit) {
        return 0;
    }
    return static_cast<std::uint16_t>(static_cast<std::uint32_t>(static_cast<std::int32_t>(rounded)) & kDataMask);
}

float from_f88(std::uint16_t data) {
    return static_cast<float>(static_cast<std::int16_t>(data)) / kF88PerUnit;
}

}  // namespace ot3::link
