#include "tampered.h"

namespace ot3::sim {

void TamperedThermostat::start(StartReason reason, const StepInput& first) {
    good_->start(reason, first);
    state_ = good_->state();
    last_ms_ = first.now_ms;
    running_ms_ = 0;
}

void TamperedThermostat::step(const StepInput& input, std::vector<std::uint8_t>& to_stm32) {
    const std::uint32_t passed_ms = input.now_ms - last_ms_;
    last_ms_ = input.now_ms;
    running_ms_ += passed_ms;
    total_ms_ += passed_ms;
    std::vector<std::uint8_t> sent;
    good_->step(input, sent);
    const ThermostatState right = good_->state();
    const Moment moment{.input = input, .right = right, .running_ms = running_ms_, .total_ms = total_ms_};
    state_ = right;
    if (fault_.state) {
        fault_.state(moment, state_);
    }
    for (const std::uint8_t byte : sent) {
        const std::optional<UartFrame> frame = reader_.push(byte);
        if (frame && frame->id == frame_id::kOpenThermRequest && frame->payload.size() == sizeof(std::uint32_t)) {
            Word word = unpack(
                from_little_endian(std::span<const std::uint8_t>{frame->payload}.first<sizeof(std::uint32_t)>()));
            change(moment, word);
            append_frame(to_stm32, frame_id::kOpenThermRequest, little_endian(pack(word)));
        }
    }
}

void TamperedThermostat::change(const Moment& moment, Word& word) const {
    constexpr std::uint8_t kHeatingBit = 0x01;
    if (fault_.state && word.id == data_id::kStatus) {
        const auto others = static_cast<std::uint8_t>(word.high() & ~kHeatingBit);
        word.data = bytes(static_cast<std::uint8_t>(others | (state_.heating ? kHeatingBit : 0)), 0);
    }
    if (fault_.state && word.id == data_id::kFlowSetpoint) {
        word.data = f88(static_cast<double>(state_.flow_setpoint_c));
    }
    if (fault_.word) {
        fault_.word(moment, word);
    }
}

MakeThermostat tampered(const MakeThermostat& good, const Tampering& fault) {
    return [good, fault] { return std::make_unique<TamperedThermostat>(good(), fault); };
}

}  // namespace ot3::sim
