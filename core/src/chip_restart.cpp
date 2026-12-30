#include "ot3/chip_restart.h"

#include <algorithm>

#include "ot3/elapsed.h"
#include "ot3/ot_answers.h"

namespace ot3::link {

namespace {

constexpr std::uint32_t kMinuteMs = 60'000;

// Reasons for the numbers: design decision 60.
constexpr std::uint32_t kChipSilentMs = 90'000;
constexpr std::uint32_t kWordsWithoutReport = 20;
constexpr std::uint32_t kBoilerSilentMs = 10 * kMinuteMs;
constexpr std::uint32_t kLongestStepMs = 1000;
constexpr std::uint32_t kReportsWithinMs = 5000;  // a lost word costs 2.1 s; two in a row are still no silence

constexpr std::uint32_t kEarlyRestarts = 3;
constexpr std::uint32_t kEarlyGapMs = 10 * kMinuteMs;
constexpr std::uint32_t kLateGapMs = 60 * kMinuteMs;

/// Stands still at the limit, so that no silence is too long for the counter.
std::uint32_t add_up_to(std::uint32_t limit, std::uint32_t sum, std::uint32_t more) {
    return more < limit - sum ? sum + more : limit;
}

}  // namespace

void ChipRestart::on_answer(const OpenThermAnswer& answer) {
    has_reported_ = true;
    if (!is_accepted_answer(answer.word)) {
        return;
    }
    boiler_silent_ms_ = 0;
    if (since_restart_ms_ == kLateGapMs) {
        in_a_row_ = 0;
    }
}

std::optional<ChipRestart::Reason> ChipRestart::pass(const PassInput& input) {
    const std::uint32_t passed_ms = elapsed_ms(input.now_ms, last_pass_ms_);
    last_pass_ms_ = input.now_ms;
    since_restart_ms_ = add_up_to(kLateGapMs, since_restart_ms_, passed_ms);
    measure_silence(input, passed_ms);
    const bool boiler_is_silent = has_reported_ && boiler_silent_ms_ == kBoilerSilentMs;
    has_reported_ = false;
    if (!may_restart_again()) {
        return std::nullopt;
    }
    if (chip_is_silent_) {
        return Reason::ChipSilent;
    }
    return switches_.if_boiler_not_heard && boiler_is_silent ? std::optional(Reason::BoilerNotHeard) : std::nullopt;
}

/// During an update there is no silence, so no pulse either. A pass that took long counts as a short one: while the
/// main loop stood still nobody has read the UART.
void ChipRestart::measure_silence(const PassInput& input, std::uint32_t passed_ms) {
    const std::uint32_t step_ms = std::min(passed_ms, kLongestStepMs);
    if (has_reported_ || input.updating) {
        chip_silent_ms_ = 0;
        words_at_report_ = input.words_sent;
    } else {
        chip_silent_ms_ = add_up_to(kChipSilentMs, chip_silent_ms_, step_ms);
    }
    if (input.updating) {
        boiler_silent_ms_ = 0;
    } else if (chip_silent_ms_ <= kReportsWithinMs) {
        boiler_silent_ms_ = add_up_to(kBoilerSilentMs, boiler_silent_ms_, step_ms);
    }
    chip_is_silent_ = switches_.if_silent && chip_silent_ms_ == kChipSilentMs &&
                      input.words_sent - words_at_report_ >= kWordsWithoutReport;
}

bool ChipRestart::may_restart_again() const {
    if (in_a_row_ == 0) {
        return true;
    }
    return since_restart_ms_ >= (in_a_row_ < kEarlyRestarts ? kEarlyGapMs : kLateGapMs);
}

void ChipRestart::on_restarted() {
    since_restart_ms_ = 0;
    ++in_a_row_;
    ++since_start_;
}

}  // namespace ot3::link
