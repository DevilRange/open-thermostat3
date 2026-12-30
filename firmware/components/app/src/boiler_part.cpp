#include "boiler_part.h"

#include <esp_log.h>

#include <algorithm>
#include <limits>
#include <utility>

#include "ot3/board/console_port.h"
#include "ot3/deviations.h"
#include "ot3/elapsed.h"
#include "ot3/mode_table.h"
#include "reserved_memory.h"

namespace ot3::app {

control::Orders first_orders(const control::ControlSettings& settings) {
    constexpr float kUnknown = std::numeric_limits<float>::quiet_NaN();
    control::Orders orders;
    orders.revision = std::numeric_limits<std::uint32_t>::max();  // the main loop counts from 1
    orders.mode = control::decide_mode({}, settings.heating, false, firmware_deviations());
    orders.outside_c = kUnknown;
    orders.curve_outside = {.value_c = kUnknown, .origin = control::CurveOutside::Origin::None};
    orders.heating = settings.heating;
    orders.hot_water = settings.hot_water;
    orders.boiler = settings.boiler;
    return orders;
}

void BoilerPart::start(std::uint32_t now_ms, const link::CapabilityRecord& stored,
                       const hybrid::LearnedValues& learned) {
    side_.emplace(firmware_deviations(), now_ms, stored);
    burner_ = &reserved::new_burner_memory();
    side_->use_burner_diary(&burner_->diary);
    capabilities_ = stored;
    learned_ms_ = now_ms;
    hybrid_.restore(learned);
    state_now_.capabilities = stored;
    state_now_.presence = side_->link().presence;  // so that a task that never runs shows as a lost boiler too
    state_.set(state_now_);
}

void BoilerPart::tell(const BoilerInput& input) {
    // The settings first: the task reads in the opposite order, so whatever is asked for finds the settings that go
    // with it, or newer ones.
    input_.set(input);
    asked_.set(demands_);
    if (const auto integral = std::exchange(integral_to_tell_, std::nullopt)) {
        new_integral_.set(integral);
    }
}

void BoilerPart::take_over_learned(const hybrid::LearnedChanges& changes) {
    new_learned_.set(hybrid::joined(new_learned_.take(), changes));  // with what the task has not seen yet
    ++demands_.learned_changes;
}

void BoilerPart::take_answer(std::uint32_t now_ms, const link::OpenThermAnswer& answer) {
    stm32_has_answered_ = true;
    if (!side_) {
        return;
    }
    const link::AnswerResult result = side_->take_answer(now_ms, answer);
    log_word(result.received);
    if (result.store_outside_was_not_zero) {
        capabilities_.outside_was_not_zero = true;
    }
}

/// Spec 02, 4.9, "Diagnostic output".
void BoilerPart::log_word(const link::TrafficEntry& entry) {
    traffic_log_.add(entry);
    if (input_now_.logs_words) {
        board::ConsolePort::write(link::TrafficLine(entry, firmware_deviations().full_log_words).text());
    }
}

BoilerWork::Pass BoilerPart::pass(std::uint32_t now_ms) {
    if (!side_) {
        constexpr std::uint32_t kPauseMs = 100;
        return {.sleep_ms = kPauseMs};
    }
    BoilerSide& side = *side_;
    ++passes_;
    // Before the settings, which were set before these two; see tell().
    const auto integral = new_integral_.take();
    const Demands asked = asked_.get();
    input_.read(input_now_);
    const BoilerInput& input = input_now_;
    orders_seen_ = input.orders.revision;
    hybrid_.prepare(side, input.orders, input.hybrid, input.pulses_at_lowest_power,
                    input.time.valid ? static_cast<std::int8_t>(input.time.hour) : hybrid::kHourUnknown);
    meet_demands(now_ms, side, asked);
    const BoilerSide::PassResult result = side.pass(now_ms, input.orders, input.time, hybrid_);
    if (integral) {
        side.set_integral_by_user(*integral, hybrid_);
    }
    if (hybrid_.take_limit_ignored()) {
        side.set_modulation_limit_ignored(true);
    }
    if (result.link.sent) {
        log_word(*result.link.sent);
    }
    if (result.link.stm32_timed_out) {
        ESP_LOGW("OT", "no answer from the STM32");
    }
    if (result.legionella == control::LegionellaRun::Check::RefusedByBoiler) {
        ESP_LOGW("OT", "the boiler does not take the temperature for the run against legionella");
    }
    keep_what_was_learned(now_ms);
    keep_integral(now_ms);
    publish(now_ms);
    return {
        .send = result.link.sent.has_value(),
        .word = result.link.sent ? result.link.sent->word : 0,
        .sleep_ms = result.link.sleep_ms,
    };
}

bool BoilerPart::start_calibration(std::uint32_t now_ms) {
    const BoilerState state = state_.get();
    if (state.calibrating || state.modulation_limit_ignored || is_boiler_lost(state, now_ms)) {
        return false;
    }
    ++demands_.calibration_orders;
    demands_.calibration_wanted = true;
    return true;
}

void BoilerPart::cancel_calibration() {
    ++demands_.calibration_orders;
    demands_.calibration_wanted = false;
}

bool BoilerPart::boost_hot_water(std::uint32_t now_ms) {
    const BoilerState state = state_.get();
    if (is_boiler_lost(state, now_ms) || !state.model.dhw_setpoint_writable) {
        return false;
    }
    ++demands_.hot_water_boosts;
    return true;
}

void BoilerPart::meet_demands(std::uint32_t now_ms, BoilerSide& side, const Demands& asked) {
    if (asked.curve_edits != done_.curve_edits) {
        hybrid_.forget_learned_flow();
    }
    if (asked.learned_resets != done_.learned_resets) {
        hybrid_.forget_everything_learned();
        side.set_modulation_limit_ignored(false);
    }
    hybrid_.take_over(new_learned_.take());  // after the resets, which came before them
    if (asked.calibration_orders != done_.calibration_orders) {
        if (!asked.calibration_wanted) {
            hybrid_.cancel_calibration();
        } else if (!hybrid_.start_calibration(now_ms)) {
            ESP_LOGW("OT", "the calibration of the lowest boiler power cannot start");
        }
    }
    if (asked.hot_water_boosts != done_.hot_water_boosts) {
        side.start_boost(now_ms, control::LegionellaRun::kMinutes, control::LegionellaRun::kSetpointC);
    }
    done_ = asked;
}

std::optional<hybrid::LearnedValues> BoilerPart::take_learned() {
    const LearnedByHybrid learned = state_.get().learned;
    if (learned.number == taken_number_) {
        return std::nullopt;
    }
    taken_number_ = learned.number;
    const bool is_current = learned.after.curve_edits == demands_.curve_edits &&
                            learned.after.learned_resets == demands_.learned_resets &&
                            learned.after.learned_changes == demands_.learned_changes;
    return is_current ? std::optional(learned.values) : std::nullopt;
}

/// Once per hour (spec 02, 4.7; spec 04b, 4.1).
void BoilerPart::keep_what_was_learned(std::uint32_t now_ms) {
    constexpr std::uint32_t kPeriodMs = 3'600'000;
    if (side_ && has_elapsed(now_ms, learned_ms_, kPeriodMs)) {
        learned_ms_ = now_ms;
        capabilities_ = side_->hourly_capability_record(capabilities_);
        LearnedByHybrid& learned = state_now_.learned;
        ++learned.number;
        learned.after = done_;
        learned.values = hybrid_.learned();
    }
}

void BoilerPart::hand_over_integral_message(std::string_view text) {
    MessageText message;
    if (text.size() > message.characters.size()) {
        return;
    }
    std::ranges::copy(text, message.characters.begin());
    message.size = text.size();
    integral_message_.set(message);
}

/// Every 250 to 500 ms, because the pauses of the task are at most 500 ms, with or without a network (B155). The
/// original does it every 250 ms, but only with a network. A stored value comes back 10 s after the start, or up to
/// 130 s after it if a message had to wait for the clock, and never later.
void BoilerPart::keep_integral(std::uint32_t now_ms) {
    constexpr std::uint32_t kPeriodMs = 250;
    if (!side_ || !kept_integral_.has_started() || !has_elapsed(now_ms, integral_ms_, kPeriodMs)) {
        return;
    }
    integral_ms_ = now_ms;
    if (const auto message = integral_message_.take()) {
        static_cast<void>(
            side_->take_integral_message(now_ms, std::string_view(message->characters.data(), message->size)));
    }
    const BoilerSide::IntegralResult result =
        side_->integral_pass({.now_ms = now_ms, .unix_time_s = input_now_.unix_time_s, .network = input_now_.network},
                             KeptIntegral::read(), hybrid_);
    if (result.order.write_rtc) {
        KeptIntegral::write(result.value);
        state_now_.integral_restored = true;  // saving starts when the restoring is over
    }
    if (result.order.publish) {
        integral_to_publish_.set(control::integral_text(result.value, input_now_.unix_time_s));
    }
}

void BoilerPart::publish(std::uint32_t now_ms) {
    if (!side_) {
        return;
    }
    const control::Controller& controller = side_->controller();
    const link::OpenThermLink& link = side_->link();
    state_now_.model = link.boiler;
    state_now_.presence = link.presence;
    state_now_.outside = side_->outside();
    state_now_.requests = side_->granted_requests(now_ms, hybrid_);
    state_now_.flow_target_c = controller.flow_setpoint();
    if (orders_seen_ != 0) {
        state_now_.flow_cap_c = controller.limits().cap();
    }
    state_now_.integral_c = controller.pid().integral();
    state_now_.room_filtered_c = controller.room().known() ? controller.room().value() : 0.0F;
    state_now_.room_target_c = link.room_target.target_c();
    state_now_.remote = link.room_target.remote();
    state_now_.statistics = link.statistics;
    capabilities_.ch_limit_c = link.ch_limit.limit_to_undo_c();  // at once: a restart may come soon
    state_now_.capabilities = capabilities_;
    state_now_.hybrid = hybrid_.result();
    state_now_.hybrid_figures = hybrid_.figures();
    state_now_.heat_pump_likely = link.health.counters().heat_pump_likely;
    state_now_.pulses_at_lowest_power = hybrid_.pulses_at_lowest_power();
    state_now_.calibrating = hybrid_.calibration_active();
    state_now_.modulation_limit_ignored = link.health.counters().modulation_limit_ignored;
    state_now_.abilities = link.capabilities;
    state_now_.hot_water_boost = link.dhw_boost.is_active(now_ms);
    state_now_.passes = passes_;
    state_now_.stm32_has_answered = stm32_has_answered_;
    state_.set(state_now_);
    if (input_now_.orders.heating.burner_protection.left_out) {
        return;  // the report says "off", as it was made
    }
    const control::BurnerReport report = controller.burner_report();
    const board::Lock::Use use = burner_lock_.take();
    burner_->report = report;
}

void BoilerPart::read_burner_report(control::BurnerReport& target) const {
    const board::Lock::Use use = burner_lock_.take();
    target = burner_ != nullptr ? burner_->report : control::BurnerReport{};
}

}  // namespace ot3::app
