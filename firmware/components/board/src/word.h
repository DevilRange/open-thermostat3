#pragma once

#include <cstdint>

namespace ot3::board {

[[nodiscard]] constexpr std::uint16_t word_of(std::uint8_t high, std::uint8_t low) {
    constexpr unsigned kByte = 256;
    return static_cast<std::uint16_t>((high * kByte) + low);
}

}  // namespace ot3::board
