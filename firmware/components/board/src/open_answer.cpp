#include "ot3/board/open_answer.h"

#include "ot3/elapsed.h"

namespace ot3::board {

void OpenAnswer::asked(std::uint32_t now_ms) {
    silent_before_ = open_ || without_answer_;
    open_ = true;
    asked_ms_ = now_ms;
}

void OpenAnswer::answered(bool by_boiler) {
    open_ = false;
    without_answer_ = !by_boiler;
}

bool OpenAnswer::is_due(std::uint32_t now_ms) const {
    constexpr std::uint32_t kLongestAnswerMs = 1'000;  // OpenTherm allows the boiler 800 ms
    return open_ && !silent_before_ && elapsed_ms(now_ms, asked_ms_) < kLongestAnswerMs;
}

}  // namespace ot3::board
