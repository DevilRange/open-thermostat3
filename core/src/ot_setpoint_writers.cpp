#include "ot3/ot_setpoint_writers.h"

#include <cmath>

#include "ot3/ot_data_id.h"
#include "ot3/whole_degrees.h"

namespace ot3::link {

namespace {

constexpr std::uint8_t kMaxAttempts = 3;
constexpr std::uint8_t kLowestLimitC = 11;  // 10 is the setpoint for "off", so a limit has to be above it

/// Left over from a user's limit of 10, which the original wrote. 0 is no limit but "nothing to say".
bool is_harmful_limit(std::uint8_t limit_c) {
    return limit_c > 0 && limit_c < kLowestLimitC;
}

/// Also puts a value that is not a number inside.
float within_range(float setpoint_c, const BoilerModel& boiler) {
    if (!boiler.dhw_range_is_known) {
        return setpoint_c;
    }
    return std::fmin(std::fmax(setpoint_c, static_cast<float>(boiler.dhw_lower_c)),
                     static_cast<float>(boiler.dhw_upper_c));
}

}  // namespace

void Correction::request() {
    attempts_left_ = kMaxAttempts;
}

void Correction::on_result(bool is_acknowledged) {
    if (!is_written_) {
        return;
    }
    is_written_ = false;
    if (is_acknowledged) {
        attempts_left_ = 0;
    } else {
        --attempts_left_;
    }
}

DhwSetpointWriter::DhwSetpointWriter(const Deviations& deviations)
    : may_be_left_out_(deviations.no_dhw_setpoint_while_off), boost_never_lowers_(deviations.boost_never_lowers) {
    own_setpoint_again_.request();  // a restart may have interrupted a boost
}

std::optional<std::uint8_t> DhwSetpointWriter::next_value(float own_setpoint_c, const DhwBoost& boost,
                                                          const BoilerModel& boiler, std::uint32_t now_ms) {
    own_setpoint_again_.on_new_word();
    if (!boiler.dhw_setpoint_writable) {
        return std::nullopt;
    }
    const std::uint8_t own_c = whole_degrees(within_range(own_setpoint_c, boiler));
    const std::uint8_t boost_c = whole_degrees(within_range(boost.temperature_c(), boiler));
    const bool is_too_low = boost_never_lowers_ && boost.temperature_c() < own_setpoint_c;
    if (!boost.is_active(now_ms) || boost_c == own_c || is_too_low) {
        own_setpoint_again_.on_written();
        return own_c;
    }
    own_setpoint_again_.request();
    return boost_c;
}

bool DhwSetpointWriter::is_left_out(bool dhw_enable, const DhwBoost& boost, const BoilerModel& boiler,
                                    std::uint32_t now_ms) const {
    const bool has_to_be_corrected = own_setpoint_again_.is_due() && boiler.dhw_setpoint_writable;
    return may_be_left_out_ && !dhw_enable && !boost.is_active(now_ms) && !has_to_be_corrected;
}

void DhwSetpointWriter::on_answer(const Frame& answer) {
    if (answer.data_id == data_id::kDhwSetpoint) {
        own_setpoint_again_.on_result(answer.type == MessageType::WriteAck);
    }
}

void DhwSetpointWriter::on_ignored(std::uint8_t data_id) {
    if (data_id == data_id::kDhwSetpoint) {
        own_setpoint_again_.on_result(false);
    }
}

std::optional<std::uint8_t> ChLimitWriter::next_value(std::uint8_t user_limit_c, const BoilerModel& boiler) {
    const bool may_write = is_write_turn_ && boiler.max_ch_setpoint_writable;
    is_write_turn_ = !is_write_turn_;
    boiler_maximum_again_.on_new_word();
    if (!may_write) {
        return std::nullopt;
    }
    if (is_limit(user_limit_c, boiler)) {
        user_limit_ = UserLimit::InBoiler;
        limit_to_undo_c_ = restores_limit_ ? user_limit_c : std::uint8_t{0};
        low_limit_was_seen_ = false;
        return user_limit_c;
    }
    if (restores_limit_ && user_limit_ == UserLimit::InBoiler) {
        user_limit_ = UserLimit::None;
        boiler_maximum_again_.request();
    }
    if (!boiler_maximum_again_.is_due()) {
        return std::nullopt;
    }
    boiler_maximum_again_.on_written();
    return boiler.ch_upper_c;
}

void ChLimitWriter::on_answer(const Frame& answer, std::uint8_t user_limit_c, const BoilerModel& boiler) {
    if (answer.data_id != data_id::kMaxChSetpoint) {
        return;
    }
    const bool is_acknowledged = answer.type == MessageType::WriteAck;
    boiler_maximum_again_.on_result(is_acknowledged);
    if (is_limit(user_limit_c, boiler) || !restores_limit_) {
        return;
    }
    if (is_acknowledged && user_limit_ == UserLimit::None) {
        limit_to_undo_c_ = 0;  // what was written last is the boiler's own maximum
    } else if (answer.type == MessageType::ReadAck) {
        on_limit_told(high_byte(answer.data));
    }
}

/// While the user has no limit.
void ChLimitWriter::on_limit_told(std::uint8_t limit_c) {
    if (user_limit_ == UserLimit::FromBefore) {
        const bool is_ours = limit_c == limit_to_undo_c_;
        user_limit_ = is_ours ? UserLimit::InBoiler : UserLimit::None;
        limit_to_undo_c_ = is_ours ? limit_to_undo_c_ : std::uint8_t{0};
    }
    if (is_harmful_limit(limit_c) && !low_limit_was_seen_) {
        low_limit_was_seen_ = true;
        boiler_maximum_again_.request();
    }
}

void ChLimitWriter::restore(std::uint8_t limit_c) {
    limit_to_undo_c_ = restores_limit_ ? limit_c : std::uint8_t{0};
    user_limit_ = limit_to_undo_c_ != 0 ? UserLimit::FromBefore : UserLimit::None;
}

void ChLimitWriter::on_ignored(std::uint8_t data_id) {
    if (data_id == data_id::kMaxChSetpoint) {
        boiler_maximum_again_.on_result(false);
    }
}

bool ChLimitWriter::is_limit(std::uint8_t user_limit_c, const BoilerModel& boiler) const {
    const std::uint8_t lowest_c = low_limit_is_none_ ? kLowestLimitC : 1;
    return user_limit_c >= lowest_c && user_limit_c <= boiler.ch_upper_c;
}

}  // namespace ot3::link
