#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "ot3/controller.h"
#include "ot3/integral_store.h"
#include "ot3/legionella_run.h"
#include "ot3/ot_link.h"

namespace ot3 {

/// Everything that belongs to the OpenTherm task: the link with the boiler (spec 02), the control pass (spec 01), the
/// weekly legionella run and the integral that is kept over a restart. Other tasks send it copies: Orders of the
/// settings pass, answers of the STM32. Hybrid comes from outside, because the display and the web page need it too.
class BoilerSide {
public:
    /// `stored`: what was learned about the boiler before the restart.
    BoilerSide(const Deviations& deviations, std::uint32_t now_ms, const link::CapabilityRecord& stored);

    struct PassResult {
        link::PassResult link;
        control::LegionellaRun::Check legionella = control::LegionellaRun::Check::Nothing;  ///< for the log
    };
    /// One pass of the task (spec 02, 4.5). The next one is due after `link.sleep_ms`, at most 500 ms.
    /// Nothing is sent before the first Orders of a settings pass: the boiler would keep a default setpoint. The
    /// original loads its settings before it starts the task.
    [[nodiscard]] PassResult pass(std::uint32_t now_ms, const control::Orders& orders, const control::LocalTime& time,
                                  control::HybridPort& hybrid);
    /// An answer of the STM32. `store_outside_was_not_zero` is to be stored at once.
    [[nodiscard]] link::AnswerResult take_answer(std::uint32_t now_ms, const link::OpenThermAnswer& answer);

    struct IntegralResult {
        control::IntegralStore::SaveOrder order;
        float value = 0.0F;                                                  ///< to be saved as `order` says
        std::optional<control::IntegralStore::MessageResult> early_message;  ///< judged in this pass, for the log
    };
    /// Restores and saves the integral (spec 01, 4.12). To be called every 250 ms from the start, with or without a
    /// network.
    [[nodiscard]] IntegralResult integral_pass(const control::IntegralMoment& moment, float rtc_copy,
                                               control::HybridPort& hybrid);
    /// Puts a stored integral in place, within its limits.
    void restore_integral(const control::RestoredIntegral& integral, control::HybridPort& hybrid);
    /// The same for a value that the user sets. No stored one replaces it afterwards.
    void set_integral_by_user(const control::RestoredIntegral& integral, control::HybridPort& hybrid);
    /// The retained message with the integral has arrived. The broker sends it once per connection, maybe before the
    /// first Orders. Only they say which controller it has to fit, so until then the newest one is kept and there is no
    /// result: it is judged in the first `integral_pass` after them, as of the time when it arrived.
    [[nodiscard]] std::optional<control::IntegralStore::MessageResult> take_integral_message(std::uint32_t now_ms,
                                                                                             std::string_view text);

    /// More hot water for a while, on demand of the user.
    void start_boost(std::uint32_t now_ms, std::uint16_t minutes, float setpoint_c);
    /// True when the calibration has found that the boiler does not follow ID 14, false after "Reset learned values"
    /// (spec 04b, 4.4 and 4.1).
    void set_modulation_limit_ignored(bool ignored);
    /// Once per hour: what to store in place of `stored`. If the two differ, the next SettingsPass::run() needs
    /// `settings_changed`, as after any other stored change: a boiler that has reported another hot-water setpoint gets
    /// the user's one back only then (as in the original).
    [[nodiscard]] link::CapabilityRecord hourly_capability_record(const link::CapabilityRecord& stored);

    /// See Controller::use_burner_diary().
    void use_burner_diary(control::BurnerDiary* diary) { controller_.use_burner_diary(diary); }

    /// Outside temperature of the boiler, for the settings pass.
    [[nodiscard]] control::BoilerOutside outside() const;
    /// Ends of the dial for the hot-water setpoint, for the web page and MQTT.
    [[nodiscard]] link::DhwRange hot_water_choice() const;
    /// The bits that ID 0 would carry now.
    [[nodiscard]] Requests granted_requests(std::uint32_t now_ms, const control::HybridPort& hybrid) const;
    [[nodiscard]] const control::Controller& controller() const { return controller_; }
    [[nodiscard]] const link::OpenThermLink& link() const { return link_; }

private:
    struct EarlyMessage {
        std::uint32_t arrived_ms = 0;
        control::IntegralText text;
    };

    void take_over(const control::Orders& orders);
    /// Hybrid decides how much of the user's modulation limit is sent.
    void follow_modulation_limit(const control::BoilerSettings& settings, control::HybridPort& hybrid);
    [[nodiscard]] bool has_orders() const { return revision_ != 0; }
    [[nodiscard]] control::LegionellaRun::Check check_legionella(std::uint32_t now_ms, const control::LocalTime& time);
    [[nodiscard]] link::ControlRequest request(const control::HybridPort& hybrid) const;
    [[nodiscard]] control::IntegralUse integral_use() const;

    link::OpenThermLink link_;
    control::Controller controller_;
    control::LegionellaRun legionella_;
    control::IntegralStore integral_store_;
    std::optional<EarlyMessage> early_message_;  // waits for the first orders
    std::uint32_t revision_ = 0;                 // of the orders taken over last; 0 = none yet
    control::Algorithm selected_algorithm_ = control::Algorithm::Pid;
};

}  // namespace ot3
