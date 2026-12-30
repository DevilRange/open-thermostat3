#pragma once

#include <cstdint>

namespace ot3::link {

/// Message types of OpenTherm, with their numbers on the line (docs/research/opentherm.md, section 2).
enum class MessageType : std::uint8_t {
    ReadData = 0,
    WriteData = 1,
    InvalidData = 2,
    Reserved = 3,
    ReadAck = 4,
    WriteAck = 5,
    DataInvalid = 6,
    UnknownDataId = 7,
};

/// An OpenTherm word taken apart.
struct Frame {
    MessageType type = MessageType::ReadData;
    std::uint8_t data_id = 0;
    std::uint16_t data = 0;
};

/// Word for the boiler with its parity bit. Every type other than WriteData becomes ReadData (spec 02, 4.6).
[[nodiscard]] std::uint32_t build_request(MessageType type, std::uint8_t data_id, std::uint16_t data);

/// Takes any word apart. Says nothing about its parity.
[[nodiscard]] Frame parse_word(std::uint32_t word);

/// True if the number of ones in the word is even.
[[nodiscard]] bool has_good_parity(std::uint32_t word);

/// READ-ACK or WRITE-ACK.
[[nodiscard]] bool is_acknowledge(MessageType type);

[[nodiscard]] std::uint8_t high_byte(std::uint16_t data);
[[nodiscard]] std::uint8_t low_byte(std::uint16_t data);
[[nodiscard]] std::uint16_t from_high_byte(std::uint8_t high);

/// f8.8 as the original sends it: rounded to nearest, halves away from zero, lower 16 bits (spec 02, 4.6). NaN and
/// numbers from 2^23 up give 0xFFFF, numbers of -2^23 and below 0.
[[nodiscard]] std::uint16_t to_f88(float value);
[[nodiscard]] float from_f88(std::uint16_t data);

}  // namespace ot3::link
