#pragma once

#include <cstdint>

#include "ot3/hybrid_inputs.h"
#include "ot3/hybrid_modulation_limit.h"

namespace ot3::control {

struct HybridRequest {
    hybrid::RoomSensorNumber room_sensor;  ///< the one in force: the built-in one while it stands in (F01)
    std::uint32_t now_ms = 0;
    float room_c = 0.0F;  ///< filtered
    float target_c = 0.0F;
    float outside_c = 0.0F;        ///< NaN = unknown
    bool heating_enabled = false;  ///< false: only frost protection may ask for heat
};

/// The Hybrid algorithm and its calibration as the control pass sees them (specs 04 and 04b). The boiler values it
/// needs besides come to it directly from the OpenTherm link.
class HybridPort {
public:
    HybridPort() = default;
    HybridPort(const HybridPort&) = delete;
    HybridPort& operator=(const HybridPort&) = delete;
    HybridPort(HybridPort&&) = delete;
    HybridPort& operator=(HybridPort&&) = delete;

    /// Calibration of the lowest boiler power is running (04b, 4.4). Asked once at the start of each control pass,
    /// after the room filter; this is also the moment for the calibration step.
    [[nodiscard]] virtual bool calibrating(std::uint32_t now_ms, bool link_lost) = 0;
    /// The same question without a step: for the link's health check, which comes before it (spec 02, 4.10).
    [[nodiscard]] virtual bool calibration_active() const = 0;
    /// The flow setpoint while it runs, before the common limits.
    [[nodiscard]] virtual float calibration_flow() const = 0;
    /// The modulation limit in effect: `wanted`, which the user has stored, or 0 while the calibration or the pulsing
    /// holds it (04b, 4.4 and 4.5). Asked at the start of every pass of the task and after each control pass.
    [[nodiscard]] virtual hybrid::ModulationLimit modulation_limit(const hybrid::ModulationLimit& wanted) = 0;
    /// One step of the algorithm. Returns the flow setpoint, kIdleFlowC for no heating.
    [[nodiscard]] virtual float flow_setpoint(const HybridRequest& request) = 0;
    /// It works with an outside temperature, not with its fallback controller.
    [[nodiscard]] virtual bool uses_outside() const = 0;
    /// Its heating limit holds: too warm outside to heat.
    [[nodiscard]] virtual bool heating_limited() const = 0;
    /// The integral part (`trim`, spec 04), which is kept over a restart like that of the PID (spec 01, 4.12).
    [[nodiscard]] virtual float trim() const = 0;
    /// Takes a stored one back, within its limits.
    virtual void restore_trim(float trim_k) = 0;

protected:
    ~HybridPort() = default;
};

}  // namespace ot3::control
