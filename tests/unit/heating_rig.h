#pragma once

#include "control_rig.h"
#include "ot3/control_settings.h"
#include "ot3/deviations.h"

namespace ot3::test {

/// A control pass with pushed temperatures, 5 degrees outside.
struct HeatingRig : ControlRig {
    HeatingRig(control::HeatingMode mode, control::Algorithm algorithm, const Deviations& deviations = {})
        : ControlRig(deviations) {
        settings.heating.mode = mode;
        settings.heating.algorithm = algorithm;
        settings.sensors.room_source = control::RoomSource::Pushed;
        settings.sensors.outside_source = control::OutsideSource::Pushed;
        pass();
        (void)sensors.pushed_outside().push(now_ms, 5.0F);
    }
};

inline void change_limits(ControlRig& rig, float ch_min_c, float ch_max_c) {
    rig.settings.heating.ch_min_c = ch_min_c;
    rig.settings.heating.ch_max_c = ch_max_c;
    rig.change_settings();
}

}  // namespace ot3::test
