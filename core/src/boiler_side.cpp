#include "ot3/boiler_side.h"

#include <algorithm>

#include "ot3/ot_data_id.h"

namespace ot3 {

using namespace control;

namespace {

constexpr std::uint32_t kWaitForOrdersMs = 100;

}  // namespace

BoilerSide::BoilerSide(const Deviations& deviations, std::uint32_t now_ms, const link::CapabilityRecord& stored)
    : link_(link::make_link(now_ms, deviations)),
      controller_(deviations),
      legionella_(deviations),
      integral_store_(deviations, now_ms) {
    link::load_capabilities(link_, stored);
}

BoilerSide::PassResult BoilerSide::pass(std::uint32_t now_ms, const Orders& orders, const LocalTime& time,
                                        HybridPort& hybrid) {
    if (orders.revision != revision_) {
        take_over(orders);
    }
    PassResult result;
    if (!has_orders()) {
        result.link.sleep_ms = kWaitForOrdersMs;
        return result;
    }
    result.legionella = check_legionella(now_ms, time);
    follow_modulation_limit(orders.boiler, hybrid);  // a calibration may have been started or cancelled
    const link::PassInput input{
        .own_setpoint_c = orders.heating.room_setpoint_c,
        .room_known = orders.room.valid,
        .calibrating = hybrid.calibration_active(),
    };
    const link::ControlWork work = link::begin_pass(link_, now_ms, input);
    if (work != link::ControlWork::None) {
        const LinkState state{
            .lost = link_.presence.is_lost(now_ms),
            .cooling_supported = link_.boiler.cooling_supported,
            .room_target_c = link_.room_target.target_c(),
            .burn = link::burn_bits(link_.boiler),
            .boiler_fault = link_.boiler.fault,
            .status_is_old = link_.status.is_lost(now_ms),
        };
        controller_.run(now_ms, orders, state, hybrid);
        follow_modulation_limit(orders.boiler, hybrid);  // before the word of this pass
    }
    result.link = link::exchange(link_, now_ms, request(hybrid));
    return result;
}

void BoilerSide::take_over(const Orders& orders) {
    revision_ = orders.revision;
    selected_algorithm_ = orders.heating.algorithm;
    controller_.take_over(orders);
    legionella_.apply(orders.hot_water);
    link::apply_settings(
        link_,
        {
            .master_id = orders.boiler.master_id,
            .max_ch_setpoint_c = static_cast<std::uint8_t>(std::max(controller_.limits().ch_max(), std::int8_t{0})),
            // The user's; follow_modulation_limit() puts Hybrid's in place before anything uses it.
            .max_modulation_percent = orders.boiler.max_modulation_percent,
            .repeat_max_modulation = orders.boiler.repeat_max_modulation,
            .dhw_setpoint_c = orders.hot_water.setpoint_c,
            .finds_exhaust_format = orders.boiler.finds_exhaust_format,
        });
}

void BoilerSide::follow_modulation_limit(const BoilerSettings& settings, HybridPort& hybrid) {
    const hybrid::ModulationLimit limit = hybrid.modulation_limit(
        {.max_percent = settings.max_modulation_percent, .always_sent = settings.repeat_max_modulation});
    link::set_max_modulation(link_, limit.max_percent, limit.always_sent);
}

LegionellaRun::Check BoilerSide::check_legionella(std::uint32_t now_ms, const LocalTime& time) {
    const LegionellaRun::Check check = legionella_.check(now_ms, time,
                                                         {
                                                             .is_lost = link_.presence.is_lost(now_ms),
                                                             .has_tank = link_.boiler.dhw_storage_tank,
                                                             .setpoint_writable = link_.boiler.dhw_setpoint_writable,
                                                             .highest_setpoint_c = link_.boiler.dhw_upper_c,
                                                         });
    if (check == LegionellaRun::Check::Due) {
        start_boost(now_ms, LegionellaRun::kMinutes, LegionellaRun::kSetpointC);
    }
    return check;
}

link::AnswerResult BoilerSide::take_answer(std::uint32_t now_ms, const link::OpenThermAnswer& answer) {
    const link::AnswerResult result = link::handle_answer(link_, now_ms, answer);
    if (result.ch_limits_answered) {
        controller_.set_boiler_limits(
            {.ch_upper_c = link_.boiler.ch_upper_c, .max_setpoint_c = link_.boiler.max_ch_setpoint_c});
    }
    return result;
}

BoilerSide::IntegralResult BoilerSide::integral_pass(const IntegralMoment& moment, float rtc_copy, HybridPort& hybrid) {
    IntegralResult result;
    if (!has_orders()) {
        return result;
    }
    if (early_message_.has_value()) {
        result.early_message =
            integral_store_.take_message(early_message_->arrived_ms, early_message_->text.view(), integral_use());
        early_message_.reset();
    }
    if (const auto restored = integral_store_.restore(moment, rtc_copy, integral_use())) {
        restore_integral(*restored, hybrid);
    }
    result.value = integral_to_store(controller_.algorithm_in_use(), controller_.pid().integral(), hybrid.trim());
    result.order = integral_store_.save(moment, result.value);
    return result;
}

void BoilerSide::restore_integral(const RestoredIntegral& integral, HybridPort& hybrid) {
    if (integral.owner == IntegralOwner::HybridTrim) {
        hybrid.restore_trim(integral.value);
    } else {
        controller_.restore_integral(integral.value);
    }
}

void BoilerSide::set_integral_by_user(const RestoredIntegral& integral, HybridPort& hybrid) {
    integral_store_.end_restoring(integral.owner, integral_use());
    restore_integral(integral, hybrid);
}

std::optional<IntegralStore::MessageResult> BoilerSide::take_integral_message(std::uint32_t now_ms,
                                                                              std::string_view text) {
    if (has_orders()) {
        return integral_store_.take_message(now_ms, text, integral_use());
    }
    if (text.size() > IntegralText::kMostCharacters) {
        return IntegralStore::MessageResult::Unreadable;  // longer than any that we or the original send
    }
    early_message_ = EarlyMessage{.arrived_ms = now_ms, .text = {}};
    early_message_->text.append(text);
    return std::nullopt;
}

IntegralUse BoilerSide::integral_use() const {
    return {.selected = selected_algorithm_, .cap_c = controller_.limits().cap()};
}

void BoilerSide::start_boost(std::uint32_t now_ms, std::uint16_t minutes, float setpoint_c) {
    link_.dhw_boost.start(now_ms, minutes, setpoint_c);
}

void BoilerSide::set_modulation_limit_ignored(bool ignored) {
    link_.health.set_modulation_limit_ignored(ignored);
}

link::CapabilityRecord BoilerSide::hourly_capability_record(const link::CapabilityRecord& stored) {
    return link::hourly_capability_record(link_, stored);
}

BoilerOutside BoilerSide::outside() const {
    const link::Capability capability = link_.capabilities.state(link::data_id::kOutsideTemperature);
    return {
        .value_c = link_.boiler.outside_c.value,
        .valid = link_.boiler.outside_c.state == link::ValueState::Valid,
        .usable = capability == link::Capability::Probing || capability == link::Capability::Supported,
        .has_sensor = link_.boiler.outside_was_not_zero,
    };
}

link::DhwRange BoilerSide::hot_water_choice() const {
    return link::dhw_setpoint_choice(link_.boiler);
}

Requests BoilerSide::granted_requests(std::uint32_t now_ms, const HybridPort& hybrid) const {
    return link::grant(controller_.requests(hybrid), link_.boiler, link_.presence.is_lost(now_ms));
}

link::ControlRequest BoilerSide::request(const HybridPort& hybrid) const {
    return {
        .flow_setpoint_c = controller_.flow_setpoint(),
        .room_known = controller_.room().known(),
        .room_filtered_c = controller_.room().value(),
        .wishes = controller_.requests(hybrid),
        .cooling_mode = controller_.mode().cooling,
        .cooling_level_percent = controller_.cooling().level_percent(),
    };
}

}  // namespace ot3
