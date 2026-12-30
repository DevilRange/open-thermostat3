#pragma once

#include <cstdint>
#include <utility>

#include "ot3/board/pinned.h"
#include "ot3/boiler_side.h"
#include "ot3/hybrid_algorithm.h"
#include "ot3/hybrid_low_power.h"
#include "ot3/hybrid_port.h"
#include "ot3/network/readings.h"
#include "ot3/orders.h"

namespace ot3::app {

/// The Hybrid algorithm behind the interface of the control pass, with the boiler values straight from the link (specs
/// 04 and 04b, 4.2), and what holds the modulation limit at 0: the calibration of the lowest power and the pulsing
/// (04b, 4.4 and 4.5). Belongs to the OpenTherm task.
class HybridPart final : public control::HybridPort, private board::Pinned {
public:
    HybridPart() : algorithm_(hybrid::Settings{}) {}

    /// Before every pass of the task. `boiler` lives for ever. `orders` are those of this pass: from them comes whether
    /// the room sensor has failed. `pulses_at_lowest_power` is the setting `pwmId14Zero`.
    void prepare(const BoilerSide& boiler, const control::Orders& orders, const hybrid::Settings& settings,
                 bool pulses_at_lowest_power, std::int8_t local_hour);

    /// Before the first pass: what was learned before the restart.
    void restore(const hybrid::LearnedValues& values) { algorithm_.restore(values); }
    [[nodiscard]] hybrid::LearnedValues learned() const { return algorithm_.learned(); }
    /// Values that were changed in the settings (B185).
    void take_over(const hybrid::LearnedChanges& changes) { algorithm_.take_over(changes); }
    /// The user has changed the flow at the design temperature.
    void forget_learned_flow() { algorithm_.forget_learned_flow(); }
    /// Not the finding that the boiler ignores the modulation limit: that is BoilerSide's.
    void forget_everything_learned() { algorithm_.reset_learned(); }
    /// After prepare(). False if it cannot start: one is running, the boiler ignores the limit or does not answer.
    bool start_calibration(std::uint32_t now_ms);
    void cancel_calibration() { low_power_.cancel_calibration(limit_); }
    /// Once after the calibration has found out that the boiler ignores the modulation limit.
    [[nodiscard]] bool take_limit_ignored() { return std::exchange(has_found_limit_ignored_, false); }
    [[nodiscard]] bool pulses_at_lowest_power() const { return holds_while_pulsing_; }
    [[nodiscard]] const hybrid::Result& result() const { return algorithm_.result(); }
    [[nodiscard]] network::HybridFigures figures() const;

    [[nodiscard]] bool calibrating(std::uint32_t now_ms, bool link_lost) override;
    [[nodiscard]] bool calibration_active() const override { return low_power_.calibrating(); }
    [[nodiscard]] float calibration_flow() const override { return low_power_.calibration_flow_c(settings_); }
    [[nodiscard]] hybrid::ModulationLimit modulation_limit(const hybrid::ModulationLimit& wanted) override;
    [[nodiscard]] float flow_setpoint(const control::HybridRequest& request) override;
    [[nodiscard]] bool uses_outside() const override { return !algorithm_.result().on_fallback; }
    [[nodiscard]] bool heating_limited() const override { return algorithm_.result().decision.heating_limited; }
    [[nodiscard]] float trim() const override { return algorithm_.learned().trim_integral_k; }
    void restore_trim(float trim_k) override { algorithm_.set_trim_integral(trim_k); }

private:
    [[nodiscard]] hybrid::CalibrationInput calibration_input(std::uint32_t now_ms, bool link_lost) const;
    [[nodiscard]] bool may_pulse_at_lowest_power() const;

    hybrid::Settings settings_;
    hybrid::Algorithm algorithm_;
    hybrid::LowPower low_power_;
    hybrid::ModulationLimit users_limit_;
    hybrid::ModulationLimit limit_;  ///< in effect
    const BoilerSide* boiler_ = nullptr;
    std::int8_t hour_ = hybrid::kHourUnknown;
    bool room_failed_ = false;  ///< then the controller does not ask Hybrid at all, so no test can see this one
    bool decided_ = false;      ///< in the last control pass
    bool wants_lowest_power_ = false;
    bool holds_while_pulsing_ = false;
    bool has_decided_in_pass_ = false;  ///< in this pass of the task
    bool was_asked_in_pass_ = false;    ///< for the limit
    bool has_found_limit_ignored_ = false;
};

}  // namespace ot3::app
