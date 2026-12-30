#pragma once

#include <cstdint>

namespace ot3::hybrid {

inline constexpr std::uint8_t kFullModulationPercent = 100;

/// The two settings behind the maximum modulation sent to the boiler (ID 14, spec 02).
struct ModulationLimit {
    std::uint8_t max_percent = kFullModulationPercent;
    bool always_sent = false;

    friend bool operator==(const ModulationLimit&, const ModulationLimit&) = default;
};

}  // namespace ot3::hybrid
