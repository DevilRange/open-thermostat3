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

constexpr std::uint32_t kShortGapMs = 10 * kMinuteMs;
constexpr std::uint32_t kLongGapMs = 60 * kMinuteMs;
constexpr std::uint32_t kShortGapsAtFirst = 2;  // only for a boiler that is not heard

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
    if (since_restart_ms_ == kLongGapMs) {
        in_a_row_ = 0;
    }
}

std::optional<ChipRestart::Reason> ChipRestart::pass(const PassInput& input) {
    const std::uint32_t passed_ms = elapsed_ms(input.now_ms, last_pass_ms_);
    last_pass_ms_ = input.now_ms;
    since_restart_ms_ = add_up_to(kLongGapMs, since_restart_ms_, passed_ms);
    measure_silence(input, passed_ms);
    const bool boiler_is_silent = has_reported_ && boiler_silent_ms_ == kBoilerSilentMs;
    has_reported_ = false;
    if (chip_is_silent_ && has_waited_for(Reason::ChipSilent)) {
        return Reason::ChipSilent;
    }
    if (switches_.if_boiler_not_heard && boiler_is_silent && has_waited_for(Reason::BoilerNotHeard)) {
        return Reason::BoilerNotHeard;
    }
    return std::nullopt;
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

/// A silent chip has nothing to lose, so it never waits for an hour: a chip that stops again and again would be silent
/// for most of that time. A boiler that is not heard may simply be off.
bool ChipRestart::has_waited_for(Reason reason) const {
    if (in_a_row_ == 0) {
        return true;
    }
    const bool is_short = reason == Reason::ChipSilent || in_a_row_ <= kShortGapsAtFirst;
    return since_restart_ms_ >= (is_short ? kShortGapMs : kLongGapMs);
}

void ChipRestart::on_restarted() {
    since_restart_ms_ = 0;
    ++in_a_row_;
    ++since_start_;
}

}  // namespace ot3::link
