#pragma once

#include <cstdint>

namespace ot3::control {

/// Cooling demand of spec 01, 4.10, with its minimum on and off times.
class Cooling {
public:
    /// Last step of each control pass. `possible`: mode, boiler, link and room temperature allow cooling.
    void step(std::uint32_t now_ms, bool possible, float room_c, float target_c);

    [[nodiscard]] bool called() const { return called_; }
    [[nodiscard]] std::uint8_t level_percent() const { return level_percent_; }

private:
    void change(bool to_called, std::uint32_t now_ms);

    bool called_ = false;
    std::uint8_t level_percent_ = 0;
    std::uint32_t changed_ms_ = 0;  // 0 = never, as in the original
};

}  // namespace ot3::control
