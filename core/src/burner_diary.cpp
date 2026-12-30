#include "ot3/burner_diary.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "ot3/elapsed.h"
#include "ot3/requests.h"

namespace ot3::control {

namespace {

constexpr std::uint32_t kSecondMs = 1000;
constexpr std::uint32_t kMinuteMs = 60 * kSecondMs;
constexpr std::uint32_t kSecondsPerMinute = 60;

using Release = ProtectionNotes::Release;

std::uint32_t sum_of(std::uint32_t span_ms, std::uint32_t more_ms) {
    return span_ms + std::min(more_ms, std::numeric_limits<std::uint32_t>::max() - span_ms);
}

/// Only for temperatures that are known.
std::int16_t tenths(float temperature_c) {
    constexpr float kTenthsPerDegree = 10.0F;
    constexpr float kMostC = 1000.0F;
    return static_cast<std::int16_t>(std::lround(std::clamp(temperature_c, -kMostC, kMostC) * kTenthsPerDegree));
}

std::uint16_t whole_minutes(std::uint32_t seconds) {
    return static_cast<std::uint16_t>(
        std::min<std::uint32_t>(seconds / kSecondsPerMinute, std::numeric_limits<std::uint16_t>::max()));
}

/// To the nearest, but a pause that is shown never has 0.
std::uint16_t paused_minutes(std::uint32_t seconds) {
    return std::max(whole_minutes(seconds + (kSecondsPerMinute / 2)), std::uint16_t{1});
}

PauseEnd end_by(Release release) {
    switch (release) {
        case Release::TargetRaised:
            return PauseEnd::TargetRaised;
        case Release::RoomTooCool:
            return PauseEnd::RoomTooCool;
        case Release::RestOver:
            return PauseEnd::RestOver;
        case Release::EnoughDemand:
        case Release::None:
            break;
    }
    return PauseEnd::EnoughDemand;
}

PauseEnd end_by(AsideCase aside) {
    if (aside == AsideCase::TimeLimit) {
        return PauseEnd::TimeLimit;
    }
    return aside == AsideCase::SafetyLimit ? PauseEnd::SafetyLimit : PauseEnd::SteppedAside;
}

}  // namespace

void BurnerDiary::follow(const ProtectionPass& pass, const ProtectionState& present) {
    const std::uint32_t step_ms = has_passed_ ? elapsed_ms(pass.now_ms, last_pass_ms_) : 0;
    has_passed_ = true;
    last_pass_ms_ = pass.now_ms;
    advance_clock(step_ms);
    follow_burns(pass, step_ms);

    const AsideCase aside = present.notes.aside;
    if (aside != AsideCase::None && state_.notes.aside == AsideCase::None) {
        aside_since_s_ = now_s_;
    }
    state_ = present;
    if (!present.is_on) {
        end_pause(PauseEnd::SwitchedOff);
    } else if (aside != AsideCase::None) {
        end_pause(end_by(aside));
    } else {
        follow_pause(pass, present.is_held_back, present.notes, step_ms);
    }
    heat_was_sent_ = pass.flow_c > kIdleFlowC && !present.is_held_back;
}

void BurnerDiary::advance_clock(std::uint32_t step_ms) {
    const std::uint32_t span_ms = sum_of(part_of_second_ms_, step_ms);
    now_s_ += span_ms / kSecondMs;
    part_of_second_ms_ = static_cast<std::uint16_t>(span_ms % kSecondMs);
    hours_.pass(step_ms);
}

void BurnerDiary::follow_burns(const ProtectionPass& pass, std::uint32_t step_ms) {
    if (burns_.follow(pass.now_ms, step_ms, pass.boiler, heat_was_sent_)) {
        hours_.count_burn(burns_.last().seconds);
    }
    flame_seen_ = flame_seen_ || pass.boiler.flame;
    ch_active_seen_ = ch_active_seen_ || pass.boiler.ch_active;
    requested_ms_ = sum_of(requested_ms_, heat_was_sent_ ? step_ms : 0);
}

void BurnerDiary::follow_pause(const ProtectionPass& pass, bool is_held_back, const ProtectionNotes& notes,
                               std::uint32_t step_ms) {
    constexpr std::uint32_t kLongestGapMs = 2 * kMinuteMs;
    if (!pause_.is_open && !is_held_back) {
        return;
    }
    if (!pause_.is_open) {
        begin_pause(pass, notes);
    }
    pause_.release = notes.release != Release::None ? notes.release : pause_.release;
    if (is_held_back) {
        hold(pass, notes, step_ms);
    } else if (pass.flow_c > kIdleFlowC) {
        end_pause(end_by(pause_.release));
        return;
    } else {
        pause_.gap_ms = sum_of(pause_.gap_ms, step_ms);
        if (pause_.gap_ms >= kLongestGapMs) {
            end_pause(PauseEnd::NoDemand);
            return;
        }
    }
    follow_margin(notes, step_ms);
    foresee_end(notes);
}

void BurnerDiary::begin_pause(const ProtectionPass& pass, const ProtectionNotes& notes) {
    pause_ = {};
    pause_.is_open = true;
    pause_.start_s = now_s_;
    pause_.is_below_margin = !notes.at_margin;
    if (notes.has_margin) {
        pause_.asked_at_start_tenths_c = tenths(pass.wanted_c);
        pause_.started_at_tenths_c = tenths(notes.starts_at_c);
    }
}

/// A pass that holds heat back. In a gap of the demand all of this stays as it was.
void BurnerDiary::hold(const ProtectionPass& pass, const ProtectionNotes& notes, std::uint32_t step_ms) {
    constexpr std::uint32_t kShownAfterMs = 30 * kSecondMs;
    pause_.held_ms = sum_of(pause_.held_ms, step_ms);
    pause_.gap_ms = 0;
    pause_.is_resting = notes.resting;
    pause_.room_limit_tenths_c = notes.room_limit_tenths_c;
    pause_.asks_tenths_c = notes.has_margin ? tenths(pass.wanted_c) : std::int16_t{0};
    pause_.starts_at_tenths_c = notes.has_margin ? tenths(notes.starts_at_c) : std::int16_t{0};
    if (!pause_.is_shown && pause_.held_ms > kShownAfterMs) {
        // By now a wait that began before the burn was over has become a rest.
        pause_.is_shown = true;
        pause_.reason = notes.resting ? PauseReason::LastBurn : PauseReason::LowDemand;
        if (notes.resting) {
            pause_.burn_minutes = whole_minutes(burns_.last().seconds);
            pause_.burn_ended_by = burns_.last().ended_by;
        }
    }
}

/// Below the margin more waiting will follow a rest. So that the time shown does not jump to and fro, the PID has to
/// ask for enough for 2 minutes before that is taken back.
void BurnerDiary::follow_margin(const ProtectionNotes& notes, std::uint32_t step_ms) {
    constexpr std::uint32_t kSteadyMs = 2 * kMinuteMs;
    if (!notes.has_margin) {
        pause_.is_below_margin = false;
    } else if (!notes.at_margin) {
        pause_.is_below_margin = true;
        pause_.at_margin_ms = 0;
    } else {
        pause_.at_margin_ms = sum_of(pause_.at_margin_ms, step_ms);
        pause_.is_below_margin = pause_.is_below_margin && pause_.at_margin_ms < kSteadyMs;
    }
}

/// The one time: the latest moment at which the pause ends as things stand now. The 60 minutes can run out in a gap of
/// the demand; the time stays then and does not move along with the present.
void BurnerDiary::foresee_end(const ProtectionNotes& notes) {
    if (notes.resting) {
        pause_.rest_until_s = second_after(notes.rest_left_ms);
    }
    const bool only_rests = pause_.is_resting && !pause_.is_below_margin;
    if (only_rests && notes.resting && notes.rest_left_ms <= notes.limit_left_ms) {
        pause_.until_is = PauseUntil::EndOfRest;
        pause_.until_s = pause_.rest_until_s;
    } else if ((!only_rests || notes.resting) && notes.limit_left_ms > 0) {
        pause_.until_is = PauseUntil::TimeLimit;
        pause_.until_s = second_after(notes.limit_left_ms);
    }
}

/// Never earlier than the moment itself.
std::uint32_t BurnerDiary::second_after(std::uint32_t span_ms) const {
    return now_s_ + ((part_of_second_ms_ + span_ms + kSecondMs - 1) / kSecondMs);
}

void BurnerDiary::end_pause(PauseEnd end) {
    if (pause_.is_open && pause_.is_shown) {
        hours_.count_pause({.held_s = pause_.held_ms / kSecondMs, .end = end});
        keep_pause(end);
    }
    pause_.is_open = false;
    pause_.is_shown = false;
}

/// Not inlined, so that the record does not add to the stack frames of the pass.
[[gnu::noinline]] void BurnerDiary::keep_pause(PauseEnd end) {
    std::shift_right(pauses_.begin(), pauses_.end(), 1);
    pauses_.front() = {
        .start_s = pause_.start_s,
        .held_minutes = paused_minutes(pause_.held_ms / kSecondMs),
        .burn_minutes = pause_.burn_minutes,
        .asks_tenths_c = pause_.asked_at_start_tenths_c,
        .starts_at_tenths_c = pause_.started_at_tenths_c,
        .reason = pause_.reason,
        .burn_ended_by = pause_.burn_ended_by,
        .end = end,
        .aside = end == PauseEnd::SteppedAside ? state_.notes.aside : AsideCase::None,
    };
    pause_count_ = static_cast<std::uint8_t>(std::min(std::size_t{pause_count_} + 1, pauses_.size()));
}

BurnerPhase BurnerDiary::phase() const {
    if (state_.notes.aside != AsideCase::None) {
        return BurnerPhase::SteppedAside;
    }
    if (!pause_.is_shown) {
        return BurnerPhase::Ready;
    }
    return pause_.is_resting ? BurnerPhase::Resting : BurnerPhase::Waiting;
}

BurnerHint BurnerDiary::hint(const BurnerHours::Sums& sums) const {
    constexpr std::uint16_t kFewestPauses = 6;
    constexpr std::uint32_t kLongEnoughMs = 120 * kMinuteMs;
    if (sums.pauses >= kFewestPauses && 2 * sums.raised > sums.pauses) {
        return BurnerHint::TargetRaisedOften;
    }
    const bool has_reported = flame_seen_ && ch_active_seen_;
    return requested_ms_ >= kLongEnoughMs && !has_reported ? BurnerHint::NoFlameReported : BurnerHint::None;
}

BurnerReport BurnerDiary::report() const {
    const BurnerHours::Sums sums = hours_.sums();
    BurnerReport report;
    report.is_on = state_.is_on;
    report.phase = phase();
    report.aside = state_.notes.aside;
    report.hint = hint(sums);
    report.now_s = now_s_;
    report.since_s = report.phase == BurnerPhase::SteppedAside ? aside_since_s_ : pause_.start_s;
    if (report.aside == AsideCase::RoomCoolsTooFast) {
        report.aside_until_s = second_after(state_.notes.aside_left_ms);
    }
    report.pause = {
        .reason = pause_.reason,
        .burn_ended_by = pause_.burn_ended_by,
        .until_is = pause_.until_is,
        .burn_minutes = pause_.burn_minutes,
        .asks_tenths_c = pause_.asks_tenths_c,
        .asked_at_start_tenths_c = pause_.asked_at_start_tenths_c,
        .starts_at_tenths_c = pause_.starts_at_tenths_c,
        .room_limit_tenths_c = pause_.room_limit_tenths_c,
        .until_s = pause_.until_s,
        .rest_until_s = pause_.rest_until_s,
    };
    report.day = {
        .hours = hours_.full_hours(),
        .pauses = sums.pauses,
        .paused_minutes = sums.pauses > 0 ? paused_minutes(sums.paused_s) : std::uint16_t{0},
        .heating_starts = sums.burns,
        .burn_average_minutes = sums.burns > 0 ? whole_minutes(sums.burn_s / sums.burns) : std::uint16_t{0},
    };
    report.pause_count = pause_count_;
    report.pauses = pauses_;
    return report;
}

}  // namespace ot3::control
