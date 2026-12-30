#pragma once

#include "ot3/control_settings.h"
#include "ot3/deviations.h"

namespace ot3::control {

/// The on/off band of spec 01, 4.6. Heating curve and constant temperature share one object, so its state survives a
/// change between them.
class HeatingBand {
public:
    explicit HeatingBand(const Deviations& deviations) : deviations_(deviations) {}

    /// Flow setpoint, or NaN for "no heating". `outside_c` is 0 for the constant temperature. With an unknown outside
    /// temperature the state stays as it is.
    [[nodiscard]] float flow_setpoint(float target_c, float room_c, float outside_c, const BandSettings& band);

    [[nodiscard]] bool heating() const { return heating_; }

private:
    Deviations deviations_;
    bool heating_ = false;
};

}  // namespace ot3::control
