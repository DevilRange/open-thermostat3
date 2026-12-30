#pragma once

#include <cstdint>

#include "ot3/burner_diary.h"
#include "ot3/burner_protection.h"
#include "ot3/cooling.h"
#include "ot3/deviations.h"
#include "ot3/flow_limits.h"
#include "ot3/heating_band.h"
#include "ot3/hybrid_port.h"
#include "ot3/orders.h"
#include "ot3/ot_answers.h"
#include "ot3/pid.h"
#include "ot3/request_rules.h"
#include "ot3/room_filter.h"

namespace ot3::control {

/// What the control pass needs to know from the OpenTherm link (spec 02).
struct LinkState {
    bool lost = false;               ///< no accepted answer for more than 60000 ms (4.12)
    bool cooling_supported = false;  ///< ID 3
    float room_target_c = 0.0F;      ///< the user's room setpoint or the remote one (4.11)

    // For burner protection (F05) alone.
    link::BurnBits burn;
    bool boiler_fault = false;
    bool status_is_old = false;  ///< no ID 0 for more than 30 s
};

/// The control pass of spec 01, 4.3 to 4.10: turns temperatures, settings and boiler limits into flow setpoint and
/// requests. When one is due the link decides (spec 02, 4.5).
class Controller {
public:
    explicit Controller(const Deviations& deviations);

    /// To be called when `Orders::revision` has changed.
    void take_over(const Orders& orders);
    /// One control pass. Without a room value it does only what is possible then.
    void run(std::uint32_t now_ms, const Orders& orders, const LinkState& link, HybridPort& hybrid);
    /// After every answer that is about them, also if they stay the same.
    void set_boiler_limits(const BoilerLimits& boiler);
    /// A value that the integral store has assigned to the PID.
    void restore_integral(float integral_c) { pid_.set_integral(integral_c); }

    [[nodiscard]] Requests requests(const HybridPort& hybrid) const;
    [[nodiscard]] float flow_setpoint() const { return flow_c_; }     ///< ID 1; 10 = no heating
    [[nodiscard]] const RoomFilter& room() const { return filter_; }  ///< ID 24, only if known
    [[nodiscard]] const ModeDecision& mode() const { return mode_; }
    [[nodiscard]] const Pid& pid() const { return pid_; }
    [[nodiscard]] const HeatingBand& band() const { return band_; }
    [[nodiscard]] const FlowLimits& limits() const { return limits_; }
    [[nodiscard]] const Cooling& cooling() const { return cooling_; }
    [[nodiscard]] Algorithm algorithm_in_use() const { return algorithm_; }  ///< of the last control pass
    /// The display part of burner protection (F05), or none. It has to outlive the controller. No decision depends on
    /// it.
    void use_burner_diary(BurnerDiary* diary) { diary_ = diary; }
    /// What burner protection did in the last pass, for tests and the simulated house; "off" without a display part.
    [[nodiscard]] ProtectionState burner_protection() const {
        return diary_ != nullptr ? diary_->state() : ProtectionState{};
    }
    /// When burner protection acts, how long and why, for page, screen, MQTT and log. The task of the controller makes
    /// the copy, the others read that one. "Off" without a display part.
    [[nodiscard]] BurnerReport burner_report() const { return diary_ != nullptr ? diary_->report() : BurnerReport{}; }

private:
    void set_flow(std::uint32_t now_ms, const Orders& orders, const LinkState& link, HybridPort& hybrid);
    [[nodiscard]] float wanted_flow(const HybridRequest& pass, const Orders& orders, bool link_lost,
                                    HybridPort& hybrid);
    /// Burner protection (F05): the only thing that comes after the limits. It can turn heat into no heating.
    void protect_burner(float wanted_c, const Orders& orders, const LinkState& link, bool calibrating,
                        std::uint32_t now_ms);
    [[nodiscard]] float flow_without_room(bool link_lost) const;
    [[nodiscard]] float algorithm_flow(const HybridRequest& pass, const Orders& orders, HybridPort& hybrid);

    Deviations deviations_;
    RoomFilter filter_;
    Pid pid_;
    HeatingBand band_;
    FlowLimits limits_;
    Cooling cooling_;
    ModeDecision mode_;
    BurnerProtection protection_;
    BurnerDiary* diary_ = nullptr;
    Algorithm algorithm_ = Algorithm::Pid;
    float flow_c_ = kIdleFlowC;
    bool hybrid_call_ = false;
    bool hot_water_enabled_ = true;
};

}  // namespace ot3::control
