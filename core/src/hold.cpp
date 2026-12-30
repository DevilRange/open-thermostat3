#include "ot3/hold.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "ot3/calendar.h"
#include "ot3/elapsed.h"
#include "ot3/room_limits.h"
#include "ot3/schedule.h"

namespace ot3::schedule {

namespace {

using settings::Id;
using settings::Refusal;

constexpr std::uint32_t kPassEveryMs = 1000;
constexpr std::int64_t kYear2025S = 1735689600;     // a clock before 2025 was not set yet
constexpr std::uint32_t kSaveLeftEveryMs = 900000;  // 15 minutes (spec 03b, 3b-5)
constexpr std::uint32_t kMsPerSecond = 1000;
constexpr float kAwayC = 16.0F;
constexpr float kMovedK = 0.05F;  // the setpoint was changed by someone else

bool clock_is_set(std::int64_t unix_s) {
    return unix_s >= kYear2025S;
}

float rounded(float value_c) {
    constexpr float kTenths = 10.0F;
    return std::round(value_c * kTenths) / kTenths;
}

// The functions from here on are not inlined, to keep the stack of the test builds small.

/// Limits the wrong way round count as if they were swapped, as for everybody (B60), or as in the original.
[[gnu::noinline]] float limited(const settings::Settings& settings, float value_c, const ScheduleDeviations& fixes) {
    return fixes.setpoint_within_limits ? settings::kept_within_room_limits(settings, value_c)
                                        : settings::within_room_limits(settings, value_c);
}

[[gnu::noinline]] float target_after(const Point& point, const settings::Settings& settings,
                                     const ScheduleDeviations& fixes) {
    return fixes.setpoint_within_limits ? settings::target_of_point(settings, point.value_c) : point.value_c;
}

/// In the original the lower limit counts for a temperature that was sent, if the limits are the wrong way round.
[[gnu::noinline]] float sent_temperature(const settings::Settings& settings, float sent_c,
                                         const ScheduleDeviations& fixes) {
    const auto lowest_c = static_cast<float>(settings.get<Id::RoomSpMin>());
    const auto highest_c = static_cast<float>(settings.get<Id::RoomSpMax>());
    const float rounded_c = rounded(sent_c);
    return fixes.setpoint_within_limits ? rounded_c : std::min(std::max(rounded_c, lowest_c), highest_c);
}

/// `previous_c`: the setpoint from before the hold.
[[gnu::noinline]] float usual_temperature(const settings::Settings& settings, HoldMode mode, float previous_c) {
    if (mode == HoldMode::Boost) {
        return previous_c + settings.get<Id::BoostDelta>();
    }
    return mode == HoldMode::Vacation ? settings.get<Id::FrostTemp>() : kAwayC;
}

/// 0 = no end.
[[gnu::noinline]] std::uint32_t usual_minutes(const settings::Settings& settings, HoldMode mode) {
    return mode == HoldMode::Boost ? static_cast<std::uint32_t>(settings.get<Id::BoostMinutes>()) : 0;
}

}  // namespace

void Hold::replace_previous(const Point& point, const settings::Settings& settings, const PlanStorage& storage) {
    if (point.unix_s <= started_s_) {
        previous_c_ = limited(settings, target_after(point, settings, fixes_), fixes_);
        save_changes(storage);
    }
}

Refusal Hold::request(const HoldRequest& wanted, settings::Settings& settings, const PlanStorage& storage,
                      std::int64_t unix_s) {
    if (wanted.mode == HoldMode::Off) {
        if (mode_ != HoldMode::Off) {
            end(true, settings, storage, unix_s);
        }
        return Refusal::None;
    }
    if (settings.get<Id::ChMode>() == "cool") {
        return fixes_.refused_hold_told ? Refusal::NoHold : Refusal::None;
    }
    const float target_c = target_of(wanted, settings);
    const bool goes_on = mode_ != HoldMode::Off && target_c == temperature_c_ && is_stored_;
    const bool may_store = goes_on || store_none(settings, storage, unix_s);
    start(wanted, target_c, settings, unix_s);
    store_new(may_store, settings, storage);
    return Refusal::None;
}

float Hold::target_of(const HoldRequest& wanted, const settings::Settings& settings) const {
    const float previous_c = mode_ == HoldMode::Off ? settings.get<Id::RoomSp>() : previous_c_;
    return limited(settings,
                   wanted.temperature_c.has_value() ? sent_temperature(settings, *wanted.temperature_c, fixes_)
                                                    : usual_temperature(settings, wanted.mode, previous_c),
                   fixes_);
}

void Hold::start(const HoldRequest& wanted, float target_c, settings::Settings& settings, std::int64_t unix_s) {
    const bool clock_set = clock_is_set(unix_s);
    clock_s_ = clock_set ? unix_s : 0;
    if (mode_ == HoldMode::Off) {
        previous_c_ = settings.get<Id::RoomSp>();
        started_s_ = clock_set ? unix_s : 0;
    }
    mode_ = wanted.mode;
    temperature_c_ = target_c;
    stored_temperature_c_.reset();
    const std::uint32_t minutes = wanted.minutes == 0 ? usual_minutes(settings, mode_) : wanted.minutes;
    const std::uint32_t duration_s = std::min(minutes, kMostHoldMinutes) * kSecondsPerMinute;
    until_s_ = clock_set && duration_s > 0 ? unix_s + duration_s : 0;
    pending_s_ = clock_set ? 0 : duration_s;
    left_s_ = duration_s > 0 ? std::optional(duration_s) : std::nullopt;
    counted_ms_.reset();
    settings.set<Id::RoomSp>(temperature_c_);
}

void Hold::pass(settings::Settings& settings, const PlanStorage& storage, std::uint32_t now_ms, std::int64_t unix_s) {
    if (last_pass_ms_.has_value() && !has_elapsed(now_ms, *last_pass_ms_, kPassEveryMs)) {
        return;
    }
    if (mode_ == HoldMode::Off) {
        store_again(settings, storage, now_ms, unix_s);
        return;
    }
    last_pass_ms_ = now_ms;
    clock_s_ = clock_is_set(unix_s) ? unix_s : 0;
    if (settings.get<Id::ChMode>() == "cool") {
        end(true, settings, storage, unix_s);
        return;
    }
    if (has_other_setpoint(settings, storage, unix_s)) {
        end(false, settings, storage, unix_s);
        return;
    }
    if (fixes_.hold_ends_without_clock) {
        count_down(storage, now_ms, unix_s);
    }
    if (pending_s_ > 0 && clock_is_set(unix_s)) {
        until_s_ = unix_s + pending_s_;
        pending_s_ = 0;
        save_changes(storage);
    }
    if (is_over(unix_s)) {
        end(true, settings, storage, unix_s);
    }
    store_again(settings, storage, now_ms, unix_s);
}

void Hold::notice_setpoint(settings::Settings& settings, const PlanStorage& storage, std::int64_t unix_s) {
    if (fixes_.setpoint_ends_hold_at_once && mode_ != HoldMode::Off && has_other_setpoint(settings, storage, unix_s)) {
        end(false, settings, storage, unix_s);
    }
}

/// Somebody has chosen another setpoint than that of the hold.
bool Hold::has_other_setpoint(settings::Settings& settings, const PlanStorage& storage, std::int64_t unix_s) {
    if (fixes_.setpoint_within_limits) {
        follow_limits(settings, storage, unix_s);
    }
    return std::fabs(settings.get<Id::RoomSp>() - temperature_c_) > kMovedK;
}

/// If the limits of the room setpoint were changed and moved the setpoint with them, that is no other setpoint chosen
/// by somebody: the hold goes on with the new value. The value to which the start has limited the hold is stored only
/// now, if somebody has set it or changed the limits since then: a start alone writes nothing.
void Hold::follow_limits(settings::Settings& settings, const PlanStorage& storage, std::int64_t unix_s) {
    const float within_c = settings::kept_within_room_limits(settings, temperature_c_);
    const bool was_moved = within_c != temperature_c_ && settings::are_room_limits_changed(settings);
    const bool was_confirmed = stored_temperature_c_.has_value() && !settings.is_unset(Id::RoomSp);
    if (settings.get<Id::RoomSp>() == within_c && (was_moved || was_confirmed)) {
        stored_temperature_c_.reset();
        const bool may_store = store_none(settings, storage, unix_s);
        temperature_c_ = within_c;
        settings.set<Id::RoomSp>(within_c);
        store_new(may_store, settings, storage);
    }
}

/// Keeps the time that is left, for a time without a clock: that may be now, or after a restart.
void Hold::count_down(const PlanStorage& storage, std::uint32_t now_ms, std::int64_t unix_s) {
    if (!left_s_.has_value()) {
        return;
    }
    if (!counted_ms_.has_value()) {
        counted_ms_ = now_ms;
        left_saved_ms_ = now_ms;
    }
    const std::uint32_t passed_s = elapsed_ms(now_ms, *counted_ms_) / kMsPerSecond;
    *counted_ms_ += passed_s * kMsPerSecond;
    if (!clock_is_set(unix_s)) {
        *left_s_ -= std::min(passed_s, *left_s_);
    } else if (until_s_ > 0) {
        left_s_ = static_cast<std::uint32_t>(std::clamp<std::int64_t>(until_s_ - unix_s, 1, *left_s_));
    }
    pending_s_ = std::min(pending_s_, *left_s_);
    if (has_elapsed(now_ms, left_saved_ms_, kSaveLeftEveryMs)) {
        left_saved_ms_ = now_ms;
        save_changes(storage);
    }
}

std::optional<std::uint32_t> Hold::left_s() const {
    if (mode_ == HoldMode::Off) {
        return std::nullopt;
    }
    if (clock_s_ > 0 && until_s_ > 0) {
        constexpr std::int64_t kMost = std::numeric_limits<std::uint32_t>::max();
        return static_cast<std::uint32_t>(std::clamp(until_s_ - clock_s_, std::int64_t{0}, kMost));
    }
    return left_s_;
}

bool Hold::is_over(std::int64_t unix_s) const {
    return clock_is_set(unix_s) ? until_s_ > 0 && unix_s >= until_s_ : left_s_ == 0U;
}

void Hold::end(bool put_back, settings::Settings& settings, const PlanStorage& storage, std::int64_t unix_s) {
    if (put_back) {
        set_target_back(settings, unix_s);
    }
    mode_ = HoldMode::Off;
    stored_temperature_c_.reset();
    until_s_ = 0;
    started_s_ = 0;
    pending_s_ = 0;
    left_s_.reset();
    store_end(settings, storage);
}

void Hold::set_target_back(settings::Settings& settings, std::int64_t unix_s) const {
    settings.set<Id::RoomSp>(limited(settings, setpoint_after(settings, unix_s), fixes_));
}

/// The value of a schedule point that came during the hold, otherwise the setpoint from before it.
float Hold::setpoint_after(const settings::Settings& settings, std::int64_t unix_s) const {
    const TimeZone zone = zone_of(settings);
    if (!settings.get<Id::ScheduleEn>() || !is_year_2017_or_later(zone, unix_s)) {
        return previous_c_;
    }
    const std::optional<Point> in_force = point_in_force(settings.get<Id::Schedule>(), zone, unix_s, fixes_);
    const bool came_later = in_force.has_value() && in_force->unix_s > started_s_;  // always if the start is unknown
    return came_later ? target_after(*in_force, settings, fixes_) : previous_c_;
}

}  // namespace ot3::schedule
