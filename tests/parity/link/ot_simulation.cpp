#include "ot_simulation.h"

#include <algorithm>

#include "../ot_boiler_word.h"
#include "ot3/ot_frame.h"

namespace ot3::test {

namespace {

constexpr std::uint64_t kStm32TimeoutMs = 1000;
constexpr float kOwnSetpointC = 21.0F;
constexpr std::uint32_t kHangJumpMs = 1000;
constexpr std::uint32_t kShortestPassMs = 1;  // a real pass takes time too, even if it does not sleep

}  // namespace

Simulation::Simulation(const SimulationSetup& setup)
    : fixture_(setup.first_pass_ms, setup.deviations),
      first_pass_ms_(setup.first_pass_ms),
      answer_after_ms_(setup.answer_after_ms),
      peer_(setup.peer) {
    fixture_.control.inputs.mode.manual = true;
    fixture_.control.manual_setpoint_c = 40.0F;
}

std::optional<std::uint64_t> Simulation::step(std::uint64_t end_ms) {
    const bool answer_is_next = !pending_answers_.empty() && pending_answers_.front().first <= next_pass_ms_;
    const std::uint64_t time_ms = answer_is_next ? pending_answers_.front().first : next_pass_ms_;
    if (time_ms >= end_ms) {
        return std::nullopt;
    }
    fixture_.now_ms = first_pass_ms_ + static_cast<std::uint32_t>(time_ms);  // wraps like the real counter
    sent_.reset();
    received_.reset();
    if (answer_is_next) {
        receive();
    } else {
        pass(time_ms);
    }
    return time_ms;
}

void Simulation::run_until(std::uint64_t end_ms) {
    while (step(end_ms).has_value()) {
    }
}

void Simulation::pass(std::uint64_t time_ms) {
    const link::PassResult result = fixture_.pass(kOwnSetpointC, room_c_);
    next_pass_ms_ = time_ms + std::max(result.sleep_ms, kShortestPassMs);
    if (!result.sent.has_value()) {
        return;
    }
    sent_ = result.sent->word;
    check_log_time(result.sent->time_ms);
    const Peer peer = peer_for(result.sent->word);
    if (peer == Peer::Answering) {
        pending_answers_.emplace_back(time_ms + answer_after_ms_, answer_to(result.sent->word));
    } else if (peer == Peer::BoilerSilent) {
        pending_answers_.emplace_back(time_ms + kStm32TimeoutMs,
                                      link::OpenThermAnswer{.word = 0, .status = link::answer_status::kTimeout});
    }
}

Peer Simulation::peer_for(std::uint32_t word) const {
    const auto exception = peer_for_.find(link::parse_word(word).data_id);
    return peer_ == Peer::Answering && exception != peer_for_.end() ? exception->second : peer_;
}

void Simulation::receive() {
    const link::OpenThermAnswer answer = pending_answers_.front().second;
    pending_answers_.pop_front();
    received_ = answer.word;
    const link::AnswerResult result = link::handle_answer(fixture_.link, fixture_.now_ms, answer);
    if (result.ch_limits_answered) {
        fixture_.control.set_limits(fixture_.link);
    }
    check_log_time(result.received.time_ms);
}

void Simulation::check_log_time(std::uint32_t stamp_ms) {
    original_hangs_ = original_hangs_ || stamp_ms - fixture_.now_ms > kHangJumpMs;
}

link::OpenThermAnswer Simulation::answer_to(std::uint32_t word) {
    const link::Frame request = link::parse_word(word);
    const auto refused = refused_.find(request.data_id);
    if (refused != refused_.end()) {
        return {.word = boiler_word(refused->second, request.data_id, 0), .status = link::answer_status::kSuccess};
    }
    if (request.type == link::MessageType::WriteData) {
        written_[request.data_id] = request.data;
        values_[request.data_id] = request.data;
        return {.word = boiler_word(link::MessageType::WriteAck, request.data_id, request.data),
                .status = link::answer_status::kSuccess};
    }
    const auto value = values_.find(request.data_id);
    return {
        .word = boiler_word(link::MessageType::ReadAck, request.data_id, value != values_.end() ? value->second : 0),
        .status = link::answer_status::kSuccess};
}

}  // namespace ot3::test
