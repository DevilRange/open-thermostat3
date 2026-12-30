#include "ot_word.h"

#include <bit>
#include <cmath>

namespace ot3::sim {

namespace {
constexpr std::uint32_t kParityBit = 0x80000000U;
constexpr double kF88One = 256.0;
}  // namespace

bool parity_is_even(std::uint32_t bits) {
    return std::popcount(bits) % 2 == 0;
}

std::uint32_t pack(const Word& word) {
    const std::uint32_t bits =
        static_cast<std::uint32_t>(word.type) << 28U | static_cast<std::uint32_t>(word.id) << 16U | word.data;
    return parity_is_even(bits) ? bits : bits | kParityBit;
}

Word unpack(std::uint32_t bits) {
    return {.type = static_cast<WordType>(bits >> 28U & 7U),
            .id = static_cast<std::uint8_t>(bits >> 16U & 0xFFU),
            .data = static_cast<std::uint16_t>(bits & 0xFFFFU)};
}

std::uint16_t f88(double value) {
    return static_cast<std::uint16_t>(static_cast<std::int16_t>(std::lround(value * kF88One)));
}

double from_f88(std::uint16_t data) {
    return static_cast<double>(static_cast<std::int16_t>(data)) / kF88One;
}

std::uint16_t bytes(std::uint8_t high, std::uint8_t low) {
    return static_cast<std::uint16_t>(high << 8U | low);
}

}  // namespace ot3::sim
