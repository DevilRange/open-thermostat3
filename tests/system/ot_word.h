#pragma once

#include <cstdint>

/// OpenTherm words for the simulated boiler (docs/research/opentherm.md, spec 02, 4.6). Written separately from core/
/// on purpose: a mistake there must not hide itself here.
namespace ot3::sim {

enum class WordType : std::uint8_t {
    ReadData = 0,
    WriteData = 1,
    ReadAck = 4,
    WriteAck = 5,
    DataInvalid = 6,
    UnknownDataId = 7,
};

namespace data_id {
inline constexpr std::uint8_t kStatus = 0;
inline constexpr std::uint8_t kFlowSetpoint = 1;
inline constexpr std::uint8_t kRoomTemperature = 24;
inline constexpr std::uint8_t kBoilerConfig = 3;
inline constexpr std::uint8_t kFaults = 5;
inline constexpr std::uint8_t kRemoteParameters = 6;
inline constexpr std::uint8_t kMaxModulation = 14;
inline constexpr std::uint8_t kCapacity = 15;
inline constexpr std::uint8_t kModulation = 17;
inline constexpr std::uint8_t kPressure = 18;
inline constexpr std::uint8_t kFlowTemperature = 25;
inline constexpr std::uint8_t kHotWaterTemperature = 26;
inline constexpr std::uint8_t kOutsideTemperature = 27;
inline constexpr std::uint8_t kReturnTemperature = 28;
inline constexpr std::uint8_t kRoomSetpoint = 16;
inline constexpr std::uint8_t kHotWaterBounds = 48;
inline constexpr std::uint8_t kFlowBounds = 49;
inline constexpr std::uint8_t kHotWaterSetpoint = 56;
inline constexpr std::uint8_t kMaxFlowSetpoint = 57;
inline constexpr std::uint8_t kBurnerStarts = 116;
inline constexpr std::uint8_t kBurnerHours = 120;
}  // namespace data_id

struct Word {
    WordType type = WordType::ReadData;
    std::uint8_t id = 0;
    std::uint16_t data = 0;

    [[nodiscard]] std::uint8_t high() const { return static_cast<std::uint8_t>(data >> 8U); }
    [[nodiscard]] std::uint8_t low() const { return static_cast<std::uint8_t>(data & 0xFFU); }
};

[[nodiscard]] std::uint32_t pack(const Word& word);
[[nodiscard]] Word unpack(std::uint32_t bits);
[[nodiscard]] bool parity_is_even(std::uint32_t bits);

[[nodiscard]] std::uint16_t f88(double value);
[[nodiscard]] double from_f88(std::uint16_t data);
[[nodiscard]] std::uint16_t bytes(std::uint8_t high, std::uint8_t low);

}  // namespace ot3::sim
