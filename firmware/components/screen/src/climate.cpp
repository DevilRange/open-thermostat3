#include "climate.h"

#include "palette.h"

namespace ot3::screen {
namespace {

// Mode manual: from 10 °C to CH max.
constexpr float kFlowTargetMinC = 10.0F;
constexpr float kFlowTargetButtonStepC = 1.0F;

constexpr float kWaterTargetStepC = 1.0F;
constexpr float kWaterRingUnitsPerDegree = 10.0F;

}  // namespace

HeatingColors heating_colors(HeatingMode mode) {
    switch (mode) {
        case HeatingMode::Heat:
            return {.ring = palette::kHeat, .target = palette::kHeatTarget};
        case HeatingMode::Cool:
            return {.ring = palette::kCool, .target = palette::kCool};
        case HeatingMode::Manual:
            return {.ring = palette::kManual, .target = palette::kHeatTarget};
        case HeatingMode::Off:
            break;
    }
    return {.ring = palette::kOff, .target = palette::kHeatTarget};
}

TargetScale heating_scale(const HeatingView& heating) {
    TargetScale scale{
        .min_c = heating.room_target_min_c,
        .max_c = heating.room_target_max_c,
        .step_c = heating.room_target_step_c,
        .button_step_c = heating.room_target_step_c,
    };
    if (heating.mode == HeatingMode::Manual) {
        // The ring keeps the step of the room target (05d, section 6).
        scale.min_c = kFlowTargetMinC;
        scale.max_c = heating.flow_target_max_c;
        scale.button_step_c = kFlowTargetButtonStepC;
    }
    return scale;
}

float heating_temperature(const HeatingView& heating) {
    return heating.mode == HeatingMode::Manual ? heating.flow_c : heating.room_c;
}

float heating_target(const HeatingView& heating) {
    return heating.mode == HeatingMode::Manual ? heating.flow_target_c : heating.room_target_c;
}

std::uint32_t water_ring_color(const WaterView& water) {
    return water.is_on ? palette::kWaterRing : palette::kOff;
}

TargetScale water_scale(const WaterView& water) {
    return {
        .min_c = water.target_min_c,
        .max_c = water.target_max_c,
        .step_c = kWaterTargetStepC,
        .button_step_c = kWaterTargetStepC,
        .rounding = Rounding::Down,
        .ring_units_per_degree = kWaterRingUnitsPerDegree,
    };
}

}  // namespace ot3::screen
