#pragma once

#include <cstdint>

#include "thermostat_port.h"
#include "truth.h"

namespace ot3::sim {

/// One side's note for the trim of Hybrid, with the fix of B72 (spec 04, H3): from every start, and after the target
/// was lowered by more than 0.5 K, until the room was as cold as its target once or the target is raised. While it
/// stands and nothing is requested, the trim falls only down to 0. The note is not shown, so it is followed here.
class TrimNote {
public:
    /// `waits`: this side has the fix. Without it the trim always moves with the room.
    explicit TrimNote(bool waits) : waits_(waits) {}

    /// To be called in every tick.
    void update(const Truth& truth, const ThermostatState& state);
    /// Of the trim in this tick, in K per second.
    [[nodiscard]] double speed(const Truth& truth, const ThermostatState& state) const;

private:
    bool waits_;
    bool stands_ = true;
    float target_c_ = 0.0F;  // in Hybrid's last pass; 0 = none since the start
};

}  // namespace ot3::sim
