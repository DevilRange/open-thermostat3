#include "ot3/burner_protection.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <utility>

#include "ot3/elapsed.h"
#include "ot3/requests.h"

namespace ot3::control {

namespace {

constexpr std::uint32_t kSecondMs = 1000;
constexpr std::uint32_t kMinuteMs = 60 * kSecondMs;
constexpr std::uint32_t kAfterWaterMs = 10 * kMinuteMs;  // the water is hot from the tap, the room gets almost nothing
constexpr std::uint32_t kShortBurnMs = 5 * kMinuteMs;    // up to here the whole rest and the whole margin
constexpr std::uint32_t kLongBurnMs = 20 * kMinuteMs;    // from here on none
constexpr std::uint32_t kWhole = kLongBurnMs - kShortBurnMs;

/// Curve and constant temperature switch at the two points around the target; every other number means PID.
bool uses_pid(const ProtectionPass& pass) {
    return pass.algorithm != Algorithm::Curve && pass.algorithm != Algorithm::ConstantFlow;
}

bool wants_heat(const ProtectionPass& pass) {
    return pass.flow_c > kIdleFlowC;
}

/// How far the user has moved the switching points up, the larger of the two; 0 with the points as delivered. Not a
/// number if one of them is none.
float points_moved_up_k(const ProtectionPass& pass) {
    if (uses_pid(pass)) {
        return 0.0F;
    }
    const float on_k = pass.switch_on_k - defaults::kBandBottomK;
    const float off_k = pass.switch_off_k - defaults::kBandTopK;
    return std::isfinite(on_k + off_k) ? std::max({0.0F, on_k, off_k}) : on_k + off_k;
}

/// How much too cool the room is, `e` in F05.
float too_cool_by_k(const ProtectionPass& pass) {
    return pass.target_c - pass.room_c + points_moved_up_k(pass);
}

/// How much of rest and margin a burn of this length brings, of kWhole: the longer it was, the less.
std::uint32_t part_after(std::uint32_t burn_ms) {
    return kLongBurnMs - std::clamp(burn_ms, kShortBurnMs, kLongBurnMs);
}

/// The room temperature at which the comfort limit is reached, rounded down. Counted in thousandths, because as `float`
/// it would often come out a tenth too low. Only with values that are known.
std::int16_t room_limit_tenths_c(const ProtectionPass& pass, const ProtectionLevel& level) {
    constexpr float kThousandths = 1000.0F;
    constexpr float kMostMovedK = 100.0F;
    constexpr long kPerTenth = 100;
    constexpr long kOffset = 1000 * kPerTenth;  // keeps the number above 0, so that the division rounds down
    const float moved_k = std::min(points_moved_up_k(pass), kMostMovedK);
    const long limit = std::lround(pass.target_c * kThousandths) + std::lround(moved_k * kThousandths) -
                       std::lround(level.limit_k * kThousandths);
    return static_cast<std::int16_t>(((limit + (kOffset * kPerTenth)) / kPerTenth) - kOffset);
}

bool is_room_temperature(float temperature_c) {
    constexpr float kLowestC = -10.0F;
    constexpr float kHighestC = 50.0F;
    return temperature_c >= kLowestC && temperature_c <= kHighestC;  // false for NaN
}

bool are_limits_known(const ProtectionPass& pass) {
    return std::isfinite(pass.lowest_c) && std::isfinite(pass.highest_c) && pass.lowest_c <= pass.highest_c &&
           (std::isfinite(pass.wanted_c) || !wants_heat(pass)) && std::isfinite(points_moved_up_k(pass));
}

/// The first line of the table "It steps aside" that applies, without the hard limit. Not inlined, so that its table
/// does not add to the stack frame of the pass.
[[gnu::noinline]] AsideCase aside_case(const ProtectionPass& pass, std::uint32_t step_ms) {
    constexpr float kColdRoomC = 10.0F;
    constexpr std::uint32_t kLongestStepMs = 10 * kSecondMs;
    struct Line {
        AsideCase aside;
        bool applies;
    };
    const ProtectionConditions& now = pass.conditions;
    const std::array lines = {
        Line{AsideCase::HeatingOff, !now.heating_enabled},
        Line{AsideCase::Hybrid, pass.algorithm == Algorithm::Hybrid},
        Line{AsideCase::Calibration, now.calibrating},
        Line{AsideCase::ManualMode, now.manual},
        Line{AsideCase::NoAnswer, now.link_lost || now.status_is_old},
        Line{AsideCase::BoilerFault, now.boiler_fault},
        Line{AsideCase::HeatPump, now.boiler_cools},
        Line{AsideCase::RoomUnknown, !is_room_temperature(pass.room_c) || !is_room_temperature(pass.target_c)},
        Line{AsideCase::BuiltinSensor, now.builtin_sensor_stands_in},
        Line{AsideCase::ColdRoom, pass.room_c < kColdRoomC},
        Line{AsideCase::EarlyStart, now.early_start},
        Line{AsideCase::LimitsUnknown, !are_limits_known(pass)},
        Line{AsideCase::TimeJump, step_ms > kLongestStepMs},
    };
    const auto* const first = std::ranges::find(lines, true, &Line::applies);
    return first != lines.end() ? first->aside : AsideCase::None;
}

}  // namespace

std::optional<ProtectionLevel> protection_level(const BurnerProtectionSettings& settings) {
    using Limits = BurnerProtectionSettings;
    constexpr std::array<ProtectionLevel, Limits::kHighestLevel> kLevels = std::to_array<ProtectionLevel>({
        {.rest_ms = 20 * kMinuteMs, .limit_k = 0.15F, .margin_k = 1.0F},
        {.rest_ms = 25 * kMinuteMs, .limit_k = 0.15F, .margin_k = 2.0F},
        {.rest_ms = 40 * kMinuteMs, .limit_k = 0.15F, .margin_k = 3.0F},
    });
    if (settings.level == 0 || settings.level > kLevels.size()) {
        return std::nullopt;
    }
    ProtectionLevel level = kLevels.at(std::size_t{settings.level} - 1);
    if (settings.rest_minutes != 0) {
        level.rest_ms =
            kMinuteMs * std::clamp(settings.rest_minutes, Limits::kShortestRestMinutes, Limits::kLongestRestMinutes);
    }
    if (settings.limit_k > 0.0F) {
        level.limit_k = std::clamp(settings.limit_k, Limits::kLowestLimitK, Limits::kHighestLimitK);
    }
    return level;
}

bool BurnerProtection::holds_back(const ProtectionPass& pass, const ProtectionLevel& level, ProtectionNotes& notes) {
    const std::uint32_t step_ms = elapsed_ms(pass.now_ms, last_pass_ms_.value_or(pass.now_ms));
    const float too_cool_k = too_cool_by_k(pass);
    limit_.count_down(step_ms);
    AsideCase aside = aside_case(pass, step_ms);
    if (aside == AsideCase::None) {
        aside = limit_.aside();
    }
    if (cools_too_fast(pass, level, too_cool_k, aside != AsideCase::None)) {
        limit_.begin_day_aside();
        aside = limit_.aside();
    }
    notes = {};
    if (aside == AsideCase::None) {
        notes.release = follow_rules(pass, level, too_cool_k);
    } else {
        rules_ = {};
    }
    last_target_c_ = pass.target_c;
    last_pass_ms_ = pass.now_ms;

    const bool wants_hold = wants_heat(pass) && !rules_.asking;
    const bool holds = limit_.allows({
        .step_ms = step_ms,
        .heat_wanted = wants_heat(pass),
        .wants_hold = wants_hold,
        .is_too_cool = too_cool_k >= level.limit_k,
    });
    if (wants_hold && !holds) {
        aside = limit_.aside();
        rules_ = {};
    }
    notes.aside = aside;
    if (aside == AsideCase::None) {
        write_notes(pass, level, notes);
    } else if (aside == AsideCase::RoomCoolsTooFast) {
        notes.aside_left_ms = limit_.aside_left_ms();
    }
    return holds;
}

/// Looks at the room after a rest. Not inlined, so that it does not add to the stack frame of the pass.
[[gnu::noinline]] bool BurnerProtection::cools_too_fast(const ProtectionPass& pass, const ProtectionLevel& level,
                                                        float too_cool_k, bool steps_aside) {
    return watch_.finds_fast_room({
        .now_ms = pass.now_ms,
        .target_c = pass.target_c,
        .too_cool_k = too_cool_k,
        .limit_k = level.limit_k,
        .is_without_verdict = steps_aside || pass.boiler.dhw_active,
    });
}

/// The rules of F05 in their order. Returns what has just ended a reason to hold back, for the notes.
ProtectionNotes::Release BurnerProtection::follow_rules(const ProtectionPass& pass, const ProtectionLevel& level,
                                                        float too_cool_k) {
    follow_hot_water(pass);
    follow_burn(pass, level, too_cool_k);
    const Release rest = end_rest(pass, level, too_cool_k);
    const bool is_raised = take_raised_target(pass, too_cool_k);
    const Release demand = decide(pass, level, too_cool_k);
    if (is_raised) {
        return Release::TargetRaised;
    }
    if (rest == Release::None) {
        return demand;
    }
    watch_.begin(pass.now_ms, pass.target_c);
    return rest;
}

/// Rule 1: hot water ends a burn, and no rest follows.
void BurnerProtection::follow_hot_water(const ProtectionPass& pass) {
    if (pass.boiler.dhw_active) {
        rules_.lit = false;
        rules_.burning = false;
        rules_.after_water = true;
        rules_.water_last_ms = pass.now_ms;
    } else if (has_elapsed(pass.now_ms, rules_.water_last_ms, kAfterWaterMs)) {
        rules_.after_water = false;
    }
}

/// Rule 2. A burn is over only when the flame has been off for a while: a boiler that puts it out before it reports hot
/// water, a short tap and a flame that is lit again after some seconds all look like the end of a burn at first.
void BurnerProtection::follow_burn(const ProtectionPass& pass, const ProtectionLevel& level, float too_cool_k) {
    constexpr std::uint32_t kOverAfterMs = 30 * kSecondMs;

    if (wants_heat(pass) && !rules_.heat_before) {
        rules_.cut_out = false;
    }
    rules_.heat_before = wants_heat(pass);
    const bool heating_flame = pass.boiler.flame && pass.boiler.ch_active && !pass.boiler.dhw_active;
    if (heating_flame && rules_.asking) {
        see_flame(pass.now_ms);
        return;
    }
    if (!rules_.lit) {
        return;
    }
    if (!rules_.flame_is_off) {
        rules_.flame_is_off = true;
        rules_.by_boiler = rules_.asking;  // the last pass still let heat through
        rules_.no_margin = rules_.by_boiler || rules_.cut_out;
    }
    if (has_elapsed(pass.now_ms, rules_.flame_last_ms, kOverAfterMs)) {
        end_burn(level, too_cool_k);
    }
}

void BurnerProtection::see_flame(std::uint32_t now_ms) {
    if (!rules_.lit) {
        rules_.lit = true;
        rules_.is_long_burn = false;
        rules_.lit_from_ms = now_ms;
        rules_.burn_after_water = rules_.after_water;
    }
    rules_.is_long_burn = rules_.is_long_burn || has_elapsed(now_ms, rules_.lit_from_ms, kLongBurnMs);
    if (!rules_.burning) {
        rules_.burning = true;
        rules_.burn_from_ms = now_ms;
    }
    rules_.flame_last_ms = now_ms;
    rules_.flame_is_off = false;
}

/// The end of a burn, also if a raised target has taken its rest away. A burn that is too short, or short and just
/// after hot water, says nothing about the demand: it changes nothing and no rest follows.
void BurnerProtection::end_burn(const ProtectionLevel& level, float too_cool_k) {
    constexpr std::uint32_t kShortestBurnMs = 15 * kSecondMs;
    constexpr std::uint32_t kShortestRestMs = 10 * kMinuteMs;  // the boiler's own waiting time does it then
    constexpr float kNearLimitK = 0.05F;                       // a rest would end almost at once

    const std::uint32_t length_ms =
        rules_.is_long_burn ? kLongBurnMs : elapsed_ms(rules_.flame_last_ms, rules_.lit_from_ms);
    const bool may_rest = rules_.burning && elapsed_ms(rules_.flame_last_ms, rules_.burn_from_ms) >= kShortestBurnMs;
    rules_.lit = false;
    rules_.burning = false;
    rules_.cut_out = rules_.cut_out || rules_.by_boiler;
    if (length_ms < (rules_.burn_after_water ? kAfterWaterMs : kShortestBurnMs)) {
        return;
    }
    rules_.rest_part = part_after(length_ms);
    rules_.margin_part = rules_.no_margin ? 0 : rules_.rest_part;
    if (may_rest && too_cool_k < level.limit_k - kNearLimitK && rest_ms(level) >= kShortestRestMs) {
        rules_.resting = true;
        rules_.rest_from_ms = rules_.flame_last_ms;
        rules_.asking = false;
        watch_.end_as_good();
    }
}

/// How long to rest after the last burn, in whole milliseconds. The product does not fit into 32 bits.
std::uint32_t BurnerProtection::rest_ms(const ProtectionLevel& level) const {
    return static_cast<std::uint32_t>(std::uint64_t{level.rest_ms} * rules_.rest_part / kWhole);
}

/// What the PID has to ask for before heat starts.
float BurnerProtection::starts_at_c(const ProtectionPass& pass, const ProtectionLevel& level) const {
    constexpr float kMostOfRange = 0.5F;
    const float margin_k = level.margin_k * (static_cast<float>(rules_.margin_part) / static_cast<float>(kWhole));
    return pass.lowest_c + std::min(margin_k, (pass.highest_c - pass.lowest_c) * kMostOfRange);
}

/// Rule 3.
ProtectionNotes::Release BurnerProtection::end_rest(const ProtectionPass& pass, const ProtectionLevel& level,
                                                    float too_cool_k) {
    if (!rules_.resting) {
        return Release::None;
    }
    if (too_cool_k >= level.limit_k) {
        rules_.resting = false;
        return Release::RoomTooCool;
    }
    if (has_elapsed(pass.now_ms, rules_.rest_from_ms, rest_ms(level))) {
        rules_.resting = false;
        return Release::RestOver;
    }
    return Release::None;
}

/// Rule 4: somebody wants heat now. No rest may follow the burn so far, but its length counts all the same.
bool BurnerProtection::take_raised_target(const ProtectionPass& pass, float too_cool_k) {
    constexpr float kRaisedK = 0.05F;  // as float, many steps of 0.1 K are smaller than 0.1
    const bool is_raised = pass.target_c - last_target_c_.value_or(pass.target_c) > kRaisedK && too_cool_k > kRaisedK;
    if (is_raised) {
        rules_.resting = false;
        rules_.burning = false;
        rules_.asking = true;
    }
    return is_raised;
}

/// Rules 5 and 6.
ProtectionNotes::Release BurnerProtection::decide(const ProtectionPass& pass, const ProtectionLevel& level,
                                                  float too_cool_k) {
    if (!wants_heat(pass)) {
        rules_.asking = false;
        return Release::None;
    }
    if (rules_.resting || rules_.asking) {
        return Release::None;
    }
    rules_.asking = true;
    if (!uses_pid(pass)) {
        return Release::None;  // only a rest can have held back
    }
    if (too_cool_k >= level.limit_k) {
        return Release::RoomTooCool;
    }
    if (pass.wanted_c >= starts_at_c(pass, level)) {
        return Release::EnoughDemand;
    }
    rules_.asking = false;
    return Release::None;
}

void BurnerProtection::write_notes(const ProtectionPass& pass, const ProtectionLevel& level,
                                   ProtectionNotes& notes) const {
    notes.resting = rules_.resting;
    notes.rest_left_ms = rules_.resting ? rest_ms(level) - elapsed_ms(pass.now_ms, rules_.rest_from_ms) : 0;
    notes.limit_left_ms = limit_.left_ms();
    notes.has_margin = uses_pid(pass);
    notes.starts_at_c = starts_at_c(pass, level);
    notes.at_margin = pass.wanted_c >= notes.starts_at_c;
    notes.room_limit_tenths_c = room_limit_tenths_c(pass, level);
}

}  // namespace ot3::control
