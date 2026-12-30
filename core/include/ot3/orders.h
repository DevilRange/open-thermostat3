#pragma once

#include <cstdint>
#include <optional>

#include "ot3/control_settings.h"
#include "ot3/mode_table.h"
#include "ot3/outside_temperature.h"
#include "ot3/room_temperature.h"
#include "ot3/sensor_fallback.h"

namespace ot3::control {

/// What the settings pass hands to the control pass, always as one consistent copy (H19). Until the first settings pass
/// it holds defaults that nobody has asked for, and its revision is 0.
struct Orders {
    std::uint32_t revision = 0;  ///< grows whenever settings and mode table are taken over; 0 = never
    ModeDecision mode;
    RoomState room;
    FallbackState room_fallback;
    std::uint32_t room_sensor_changes = 0;  ///< grows when another sensor measures the room, or gets corrected
    bool early_start = false;               ///< the schedule is warming up before its point
    float outside_c = 0.0F;                 ///< NaN = unknown; for Hybrid, display, web and MQTT
    std::optional<float> builtin_c;         ///< `SensorInt`, to be reported only; see SettingsPass::reported_builtin
    CurveOutside curve_outside;             ///< for the heating curve and its message on the web page
    HeatingSettings heating;
    HotWaterSettings hot_water;
    BoilerSettings boiler;
};

}  // namespace ot3::control
