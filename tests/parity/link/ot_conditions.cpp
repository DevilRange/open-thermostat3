#include "ot_conditions.h"

#include "ot3/ot_answers.h"
#include "ot3/ot_frame.h"

namespace ot3::test {

void Conditions::look_at(Simulation& original) {
    constexpr std::uint32_t kLongestDeadlineMs = 2000;
    const Fixture& fixture = original.fixture();
    const link::OpenThermLink& link = fixture.link;
    now_ms_ += is_started_ ? fixture.now_ms - last_clock_ms_ : 0;
    last_clock_ms_ = fixture.now_ms;
    is_started_ = true;

    const bool has_wrapped = fixture.now_ms < now_ms_;
    wrap_is_near = wrap_is_near || has_wrapped || fixture.now_ms + kLongestDeadlineMs < fixture.now_ms;

    if (link.dhw_boost.is_active(fixture.now_ms)) {
        boost_end_ms_ = link.dhw_boost.end_ms();
        boost_is_lower = boost_is_lower || link.settings.dhw_setpoint_c > link.dhw_boost.temperature_c();
    }
    boost_is_over_for_long =
        boost_is_over_for_long || (boost_end_ms_.has_value() && fixture.now_ms - *boost_end_ms_ > (1U << 31U) &&
                                   !link.dhw_boost.is_active(fixture.now_ms));

    for (const std::uint8_t id : {link::data_id::kOutsideTemperature, link::data_id::kBurnerStarts}) {
        steady_value_blocked = steady_value_blocked || link.capabilities.state(id) == link::Capability::Quarantined;
    }
    impossible_modulation = impossible_modulation || link.boiler.modulation_percent > link::kFullModulationPercent;
    room_was_known_ = room_was_known_ || fixture.control.room_known;
    no_room_value_yet = no_room_value_yet || !room_was_known_;
    dhw_is_off = dhw_is_off || !fixture.control.inputs.hot_water_enabled;
    look_at_ch_limit(original);
    look_at_max_modulation(original, link.settings.repeat_max_modulation);
    look_at_dhw_range(original);

    if (original.received().has_value()) {
        const link::Frame answer = link::parse_word(*original.received());
        value_was_invalid = value_was_invalid || answer.type == link::MessageType::DataInvalid;
        silent_since_ms_ = link::is_accepted_answer(*original.received()) ? now_ms_ : silent_since_ms_;
    }
    silent_for_49_days = silent_for_49_days || now_ms_ - silent_since_ms_ >= (std::uint64_t{1} << 32U);
}

void Conditions::look_at_ch_limit(Simulation& original) {
    constexpr std::uint8_t kLowLimitC = 10;
    const link::OpenThermLink& link = original.fixture().link;
    const std::uint8_t limit_c = link.settings.max_ch_setpoint_c;
    low_ch_limit = low_ch_limit || (limit_c > 0 && limit_c <= kLowLimitC);
    if (original.sent().has_value()) {
        const link::Frame word = link::parse_word(*original.sent());
        ch_limit_was_written_ = ch_limit_was_written_ || (word.data_id == link::data_id::kMaxChSetpoint &&
                                                          word.type == link::MessageType::WriteData);
    }
    const bool is_removed = ch_limit_was_written_ && (limit_c == 0 || limit_c > link.boiler.ch_upper_c);
    bool reads_low = false;
    if (original.received().has_value()) {
        const link::Frame answer = link::parse_word(*original.received());
        reads_low = answer.data_id == link::data_id::kMaxChSetpoint && answer.type == link::MessageType::ReadAck &&
                    link::high_byte(answer.data) > 0 && link::high_byte(answer.data) <= kLowLimitC;
    }
    ch_limit_was_removed = ch_limit_was_removed || is_removed || reads_low;
}

/// A word with ID 14 was given up without an answer.
void Conditions::look_at_max_modulation(const Simulation& original, bool is_repeated) {
    if (original.received().has_value() && link::is_accepted_answer(*original.received())) {
        max_modulation_waits_ = false;
    }
    if (original.sent().has_value()) {
        const bool is_new_id = link::parse_word(*original.sent()).data_id != link::data_id::kMaxModulation;
        limit_was_not_heard = limit_was_not_heard || (is_new_id && max_modulation_waits_);
        max_modulation_waits_ = !is_new_id && !is_repeated;
    }
}

/// The boiler has told a range that cannot be true, or the setpoint or the boost is outside of its range.
void Conditions::look_at_dhw_range(Simulation& original) {
    if (original.received().has_value()) {
        const link::Frame answer = link::parse_word(*original.received());
        if (answer.data_id == link::data_id::kDhwBounds && answer.type == link::MessageType::ReadAck) {
            dhw_range_ = {.lower_c = link::low_byte(answer.data), .upper_c = link::high_byte(answer.data)};
        }
    }
    if (!dhw_range_.has_value()) {
        return;
    }
    const link::DhwRange range = *dhw_range_;
    const auto is_outside = [&range](float value_c) {
        return value_c < static_cast<float>(range.lower_c) || value_c > static_cast<float>(range.upper_c);
    };
    const link::OpenThermLink& link = original.fixture().link;
    const bool is_believable =
        range.lower_c < range.upper_c && range.lower_c <= 60 && range.upper_c > 30 && range.upper_c <= 100;
    const bool is_boosted = link.dhw_boost.is_active(original.fixture().now_ms);
    dhw_range_matters = dhw_range_matters || !is_believable || is_outside(link.settings.dhw_setpoint_c) ||
                        (is_boosted && is_outside(link.dhw_boost.temperature_c()));
}

}  // namespace ot3::test
