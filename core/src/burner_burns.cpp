#include <algorithm>
#include <limits>
#include <span>

#include "ot3/burner_diary.h"
#include "ot3/elapsed.h"

namespace ot3::control {

namespace {

constexpr std::uint32_t kSecondMs = 1000;
constexpr std::uint32_t kMinuteMs = 60 * kSecondMs;
constexpr std::uint32_t kHourMs = 60 * kMinuteMs;

/// Adds one without starting again from 0.
void count(std::uint8_t& number) {
    if (number < std::numeric_limits<std::uint8_t>::max()) {
        ++number;
    }
}

}  // namespace

bool HeatingBurns::follow(std::uint32_t now_ms, std::uint32_t step_ms, const link::BurnBits& boiler,
                          bool heat_was_sent) {
    // F05, rules 1 and 2.
    constexpr std::uint32_t kAfterWaterMs = 10 * kMinuteMs;
    constexpr std::uint32_t kOverAfterMs = 30 * kSecondMs;
    constexpr std::uint32_t kShortestMs = 15 * kSecondMs;

    if (boiler.dhw_active) {
        after_water_ = true;
        water_last_ms_ = now_ms;
    } else if (has_elapsed(now_ms, water_last_ms_, kAfterWaterMs)) {
        after_water_ = false;
    }
    since_start_ms_ += std::min(step_ms, std::numeric_limits<std::uint32_t>::max() - since_start_ms_);
    if (boiler.flame && boiler.ch_active && !boiler.dhw_active && heat_was_sent) {
        if (!burning_) {
            burning_ = true;
            began_after_water_ = after_water_;
            since_start_ms_ = 0;
        }
        length_ms_ = since_start_ms_;
        flame_last_ms_ = now_ms;
        flame_is_off_ = false;
        return false;
    }
    if (!burning_) {
        return false;
    }
    if (!flame_is_off_) {
        flame_is_off_ = true;
        ended_by_ = heat_was_sent ? BurnEnd::Boiler : BurnEnd::Thermostat;
    }
    if (!boiler.dhw_active && !has_elapsed(now_ms, flame_last_ms_, kOverAfterMs)) {
        return false;
    }
    burning_ = false;
    last_s_ = length_ms_ / kSecondMs;
    last_ended_by_ = ended_by_;
    return length_ms_ >= kShortestMs && !began_after_water_;
}

void BurnerHours::pass(std::uint32_t step_ms) {
    running_ms_ += std::min(step_ms, kHourMs);  // more than an hour between two passes does not happen
    if (running_ms_ >= kHourMs) {
        running_ms_ -= kHourMs;
        std::shift_right(hours_.begin(), hours_.end(), 1);
        hours_.front() = {};
        full_ = static_cast<std::uint8_t>(std::min(std::size_t{full_} + 1, kFullHours));
    }
}

void BurnerHours::count_burn(std::uint32_t seconds) {
    count(hours_.front().burns);
    hours_.front().burn_s += seconds;
}

void BurnerHours::count_pause(const EndedPause& pause) {
    Hour& hour = hours_.front();
    count(hour.pauses);
    hour.paused_s = static_cast<std::uint16_t>(
        std::min<std::uint32_t>(hour.paused_s + pause.held_s, std::numeric_limits<std::uint16_t>::max()));
    if (pause.end == PauseEnd::TargetRaised) {
        count(hour.raised);
    }
}

BurnerHours::Sums BurnerHours::sums() const {
    Sums sums;
    for (const Hour& hour : std::span(hours_).last(kFullHours)) {
        sums.burn_s += hour.burn_s;
        sums.paused_s += hour.paused_s;
        sums.burns += hour.burns;
        sums.pauses += hour.pauses;
        sums.raised += hour.raised;
    }
    return sums;
}

}  // namespace ot3::control
