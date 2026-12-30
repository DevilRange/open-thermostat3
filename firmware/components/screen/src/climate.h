#pragma once
#include <cstdint>

#include "ot3/screen/target_scale.h"
#include "ot3/screen/view.h"

// What a page and its tile in the menu have in common: colours, limits, and which value is meant.
namespace ot3::screen {

struct HeatingColors {
    std::uint32_t ring;
    std::uint32_t target;
};

[[nodiscard]] HeatingColors heating_colors(HeatingMode mode);
[[nodiscard]] TargetScale heating_scale(const HeatingView& heating);
// Mode manual shows and sets the flow temperature, the others the room temperature.
[[nodiscard]] float heating_temperature(const HeatingView& heating);
[[nodiscard]] float heating_target(const HeatingView& heating);

[[nodiscard]] std::uint32_t water_ring_color(const WaterView& water);
[[nodiscard]] TargetScale water_scale(const WaterView& water);

}  // namespace ot3::screen
