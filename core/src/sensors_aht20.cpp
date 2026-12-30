#include "ot3/sensors_aht20.h"

#include <cstddef>

namespace ot3::sensors {

namespace {

constexpr unsigned kByteBits = 8;

}  // namespace

std::uint8_t aht20_checksum(std::span<const std::uint8_t> bytes) {
    constexpr unsigned kStart = 0xFF;
    constexpr unsigned kPolynomial = 0x31;
    constexpr unsigned kHighestBit = 0x80;
    constexpr unsigned kByteMask = 0xFF;
    unsigned remainder = kStart;
    for (const std::uint8_t byte : bytes) {
        remainder ^= byte;
        for (unsigned bit = 0; bit < kByteBits; ++bit) {
            const unsigned feedback = (remainder & kHighestBit) != 0 ? kPolynomial : 0;
            remainder = ((remainder << 1U) & kByteMask) ^ feedback;
        }
    }
    return static_cast<std::uint8_t>(remainder);
}

bool aht20_is_busy(std::optional<std::uint8_t> status) {
    constexpr unsigned kBusy = 0x80;
    return (status.value_or(0) & kBusy) != 0;
}

control::RawMeasurement decode_aht20_result(std::span<const std::uint8_t> result) {
    // Layout: public drivers for this sensor, for example Adafruit_AHTX0 (BSD). The humidity comes first, and the two
    // numbers share a byte.
    constexpr std::size_t kSize = 7;
    constexpr std::size_t kChecksumAt = 6;
    constexpr std::size_t kHumidityAt = 1;
    constexpr std::size_t kSharedAt = 3;
    constexpr std::size_t kTemperatureAt = 4;
    constexpr unsigned kHalfByteBits = 4;
    constexpr std::uint32_t kLowHalf = 0xF;
    if (result.size() != kSize || aht20_checksum(result.first(kChecksumAt)) != result[kChecksumAt]) {
        return {};
    }
    const std::uint32_t shared = result[kSharedAt];
    const std::uint32_t humidity_high = (std::uint32_t{result[kHumidityAt]} << kByteBits) | result[kHumidityAt + 1];
    const std::uint32_t temperature_high = ((shared & kLowHalf) << kByteBits) | result[kTemperatureAt];
    return {
        .status = control::RawMeasurement::Status::Done,
        .temperature_raw = (temperature_high << kByteBits) | result[kTemperatureAt + 1],
        .humidity_raw = (humidity_high << kHalfByteBits) | (shared >> kHalfByteBits),
    };
}

}  // namespace ot3::sensors
