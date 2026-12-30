#pragma once

#include <cstdint>

/// OpenTherm data IDs that the thermostat uses (spec 02, 4.6 and 4.9; docs/research/opentherm.md, section 7).
namespace ot3::link::data_id {

inline constexpr std::uint8_t kStatus = 0;
inline constexpr std::uint8_t kFlowSetpoint = 1;
inline constexpr std::uint8_t kMasterConfiguration = 2;
inline constexpr std::uint8_t kBoilerConfiguration = 3;
inline constexpr std::uint8_t kFaultFlags = 5;
inline constexpr std::uint8_t kRemoteParameters = 6;
inline constexpr std::uint8_t kCoolingLevel = 7;
inline constexpr std::uint8_t kRemoteRoomSetpoint = 9;
inline constexpr std::uint8_t kMaxModulation = 14;
inline constexpr std::uint8_t kCapacity = 15;
inline constexpr std::uint8_t kRoomSetpoint = 16;
inline constexpr std::uint8_t kModulation = 17;
inline constexpr std::uint8_t kPressure = 18;
inline constexpr std::uint8_t kRoomTemperature = 24;
inline constexpr std::uint8_t kBoilerTemperature = 25;
inline constexpr std::uint8_t kDhwTemperature = 26;
inline constexpr std::uint8_t kOutsideTemperature = 27;
inline constexpr std::uint8_t kReturnTemperature = 28;
inline constexpr std::uint8_t kDhw2Temperature = 32;
inline constexpr std::uint8_t kExhaustTemperature = 33;
inline constexpr std::uint8_t kDhwBounds = 48;
inline constexpr std::uint8_t kChBounds = 49;
inline constexpr std::uint8_t kDhwSetpoint = 56;
inline constexpr std::uint8_t kMaxChSetpoint = 57;
inline constexpr std::uint8_t kOverrideFunction = 100;
inline constexpr std::uint8_t kBurnerStarts = 116;
inline constexpr std::uint8_t kBurnerHours = 120;
inline constexpr std::uint8_t kMasterProtocolVersion = 124;
inline constexpr std::uint8_t kBoilerProtocolVersion = 125;
inline constexpr std::uint8_t kMasterProduct = 126;
inline constexpr std::uint8_t kBoilerProduct = 127;

}  // namespace ot3::link::data_id
