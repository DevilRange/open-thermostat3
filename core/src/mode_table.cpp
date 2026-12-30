#include "ot3/mode_table.h"

namespace ot3::control {

namespace {

/// Whether a failed sensor may lead to heating with the setpoint for that case.
bool heats_on_failure(const HeatingSettings& settings, const Deviations& deviations) {
    // The original does it in every mode but cool, so also in mode off and with a mode it does not know (K02).
    const bool mode_allows =
        deviations.off_ignores_sensor_failure ? settings.mode == HeatingMode::Heat : settings.mode != HeatingMode::Cool;
    return mode_allows && settings.heat_on_sensor_failure;
}

}  // namespace

ModeDecision decide_mode(const ModeDecision& previous, const HeatingSettings& settings, bool sensor_failed,
                         const Deviations& deviations) {
    if (settings.mode == HeatingMode::Manual) {
        return {.ch_enable = true, .manual = true, .manual_setpoint_c = settings.manual_setpoint_c, .cooling = false};
    }
    if (sensor_failed) {
        return {
            .ch_enable = heats_on_failure(settings, deviations),
            .manual = true,
            .manual_setpoint_c = settings.sensor_failure_setpoint_c,
            .cooling = false,
        };
    }
    return {
        .ch_enable = settings.mode == HeatingMode::Heat,
        .manual = false,
        .manual_setpoint_c = previous.manual_setpoint_c,
        .cooling = settings.mode == HeatingMode::Cool,
    };
}

}  // namespace ot3::control
