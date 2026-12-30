#include "ot3/ot_adapter.h"

namespace ot3::link {

namespace {

constexpr std::uint32_t kAnswerTimeoutMs = 2000;
constexpr std::uint32_t kPauseMs = 100;

}  // namespace

void LinkAdapter::on_word_sent(std::uint32_t now_ms) {
    state_ = State::Waiting;
    deadline_.set(now_ms, kAnswerTimeoutMs);
}

void LinkAdapter::on_answer(std::uint32_t now_ms) {
    state_ = State::Pause;
    deadline_.set(now_ms, kPauseMs);
}

bool LinkAdapter::tick(std::uint32_t now_ms) {
    if (!deadline_.has_passed(now_ms)) {
        return false;
    }
    const bool timed_out = state_ == State::Waiting;
    state_ = State::Idle;
    deadline_.clear();
    return timed_out;
}

}  // namespace ot3::link
