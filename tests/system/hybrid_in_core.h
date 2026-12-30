#pragma once

#include <cstdint>

#include "ot3/boiler_side.h"
#include "ot3/hybrid_algorithm.h"
#include "ot3/hybrid_port.h"
#include "thermostat_port.h"

namespace ot3::sim {

/// The Hybrid algorithm of the core behind the interface of the control pass, with the boiler values from the link.
/// Learned values survive a restart as they were at the last full hour. The calibration never runs: hybrid::LowPower is
/// not connected to anything yet.
class HybridInCore final : public control::HybridPort {
public:
    explicit HybridInCore(const hybrid::HybridDeviations& deviations)
        : deviations_(deviations), algorithm_(settings_, deviations) {}

    /// Before the core starts.
    void restart();
    /// Before every step: where the boiler values come from, and the local hour.
    void prepare(const BoilerSide& boiler, std::int8_t hour, std::uint32_t now_ms);
    [[nodiscard]] const hybrid::Result& result() const { return algorithm_.result(); }
    [[nodiscard]] HybridMemory memory() const;
    [[nodiscard]] HybridPhase phase() const;

    [[nodiscard]] bool calibrating(std::uint32_t now_ms, bool link_lost) override;
    [[nodiscard]] bool calibration_active() const override { return false; }
    [[nodiscard]] float calibration_flow() const override { return 65.0F; }
    [[nodiscard]] hybrid::ModulationLimit modulation_limit(const hybrid::ModulationLimit& wanted) override {
        return wanted;
    }
    [[nodiscard]] float flow_setpoint(const control::HybridRequest& request) override;
    [[nodiscard]] bool uses_outside() const override { return !algorithm_.result().on_fallback; }
    [[nodiscard]] bool heating_limited() const override { return algorithm_.result().decision.heating_limited; }
    [[nodiscard]] float trim() const override { return algorithm_.learned().trim_integral_k; }
    void restore_trim(float trim_k) override { algorithm_.set_trim_integral(trim_k); }

private:
    void follow_assist(const control::HybridRequest& request);
    void follow_guard(float flow_c);

    hybrid::Settings settings_;
    hybrid::HybridDeviations deviations_;
    hybrid::Algorithm algorithm_;
    hybrid::LearnedValues saved_;
    std::uint32_t saved_ms_ = 0;
    bool has_decided_ = false;  // in the last control pass
    double assist_k_ = 0.0;     // what the reach assist has added to the curve
    std::uint32_t assist_ms_ = 0;
    float guard_c_ = hybrid::kNoValue;
    float last_flow_c_ = hybrid::kNoValue;
    const BoilerSide* boiler_ = nullptr;
    std::int8_t hour_ = hybrid::kHourUnknown;
};

}  // namespace ot3::sim
