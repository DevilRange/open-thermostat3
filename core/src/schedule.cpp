#include "ot3/schedule.h"

#include <algorithm>
#include <string_view>
#include <utility>

#include "ot3/calendar.h"
#include "ot3/elapsed.h"
#include "ot3/our_entries.h"
#include "ot3/room_limits.h"
#include "ot3/settings_storage.h"

namespace ot3::schedule {

namespace {

using settings::Id;

constexpr std::uint32_t kCheckEveryMs = 20000;  // spec 03b, 5

[[gnu::noinline]] std::optional<Point> read_last_point(Storage& ours) {
    const std::optional<std::int64_t> unix_s = read_number<std::int64_t>(ours, our_entries::kPointTime);
    const std::optional<float> value_c = read_number<float>(ours, our_entries::kPointValue);
    if (!unix_s.has_value() || !value_c.has_value()) {
        return std::nullopt;
    }
    return Point{.unix_s = *unix_s, .value_c = *value_c};
}

[[gnu::noinline]] bool is_clock_set(const settings::Settings& settings, std::int64_t unix_s) {
    return is_year_2017_or_later(zone_of(settings), unix_s);
}

/// In the mode cool the points only pass.
[[gnu::noinline]] bool is_in_use(const settings::Settings& settings) {
    return settings.get<Id::ScheduleEn>() && settings.get<Id::ChMode>() != "cool";
}

}  // namespace

// Not inlined, to keep the stack of the test builds small.
[[gnu::noinline]] TimeZone zone_of(const settings::Settings& settings) {
    return TimeZone::parse(settings.get<Id::Tz>()).value_or(TimeZone());
}

bool is_year_2017_or_later(const TimeZone& zone, std::int64_t unix_s) {
    constexpr std::int64_t kYear2017S = 1483228800;
    return zone.local_from_unix(unix_s) >= kYear2017S;
}

Schedule::Schedule(const settings::Settings& settings, const PlanStorage& storage, const ScheduleDeviations& fixes)
    : fixes_(fixes),
      was_on_(settings.get<Id::ScheduleEn>()),
      seen_revision_(settings.revision()),
      optimum_start_(settings.get<Id::LearnM0>(), fixes.one_early_start_per_point) {
    if (fixes_.missed_point_applied) {
        last_point_ = read_last_point(storage.ours());
        want(TakeOver::ApplyIfMissed);
    }
}

void Schedule::pass(settings::Settings& settings, Hold& hold, const PlanStorage& storage,
                    const Surroundings& surroundings) {
    if (!is_running(settings, hold, storage, surroundings.unix_s)) {
        return;
    }
    if (applies_in_time() && take_over_ == TakeOver::Nothing) {
        apply_if_due(settings, storage, surroundings.unix_s);
    }
    if (phase_ == Phase::NoPoint || !is_check_due(surroundings.now_ms)) {
        return;
    }
    take_over(settings, hold, storage, surroundings.unix_s);
    if (phase_ == Phase::Search) {
        search(settings, surroundings.unix_s);
    } else {
        wait(settings, storage, surroundings);
    }
}

void Schedule::catch_up(settings::Settings& settings, Hold& hold, const PlanStorage& storage, std::int64_t unix_s) {
    if (!applies_in_time() || !is_running(settings, hold, storage, unix_s)) {
        return;
    }
    take_over(settings, hold, storage, unix_s);
    if (phase_ == Phase::Search) {
        search(settings, unix_s);
    }
    apply_if_due(settings, storage, unix_s);
}

/// False if nothing may be applied now: switched off, or a pause. Switched off, everything stands still: in the
/// original the point that was waited for is still there when it is switched on.
bool Schedule::is_running(settings::Settings& settings, Hold& hold, const PlanStorage& storage, std::int64_t unix_s) {
    notice_changes(settings);
    if (!was_on_) {
        return false;
    }
    notice_pause(settings, hold, storage, unix_s);
    if (paused_) {
        phase_ = Phase::Search;
        take_over(settings, hold, storage, unix_s);
    }
    return !paused_;
}

void Schedule::apply_if_due(settings::Settings& settings, const PlanStorage& storage, std::int64_t unix_s) {
    if (phase_ == Phase::Waiting && unix_s >= next_.unix_s) {
        apply(settings, next_.value_c);
        remember(next_, settings, storage);
        phase_ = Phase::Search;
    }
}

/// The time since the last check runs on while there is nothing to do, so after a longer pause the check comes at once.
bool Schedule::is_check_due(std::uint32_t now_ms) {
    const bool due = last_check_ms_.has_value() && has_elapsed(now_ms, *last_check_ms_, kCheckEveryMs);
    if (due || !last_check_ms_.has_value()) {
        last_check_ms_ = now_ms;
    }
    return due;
}

void Schedule::notice_changes(const settings::Settings& settings) {
    const bool on = settings.get<Id::ScheduleEn>();
    if (settings.changed_since(Id::Schedule, seen_revision_)) {
        phase_ = Phase::Search;
        want(fixes_.missed_point_applied ? TakeOver::ApplyIfNew : TakeOver::Nothing);
    }
    if (fixes_.time_zone_acts_at_once && settings.changed_since(Id::Tz, seen_revision_)) {
        phase_ = Phase::Search;
        want(TakeOver::ApplyIfNew);
    }
    if (fixes_.learned_values_follow_settings && settings.changed_since(Id::LearnM0, seen_revision_)) {
        optimum_start_.take_rate(settings.get<Id::LearnM0>());
    }
    if (!on) {
        take_over_ = TakeOver::Nothing;
    } else if (fixes_.switching_on_applies && !was_on_) {
        phase_ = Phase::Search;
        want(TakeOver::Apply);
    }
    was_on_ = on;
    seen_revision_ = settings.revision();
}

/// During a hold and in the mode cool nothing is applied. Points that pass meanwhile count as done (spec 03b, 8.1), but
/// not one between the last pass of the pause and this one: a request may have ended the hold before it.
void Schedule::notice_pause(settings::Settings& settings, const Hold& hold, const PlanStorage& storage,
                            std::int64_t unix_s) {
    const bool was_paused =
        std::exchange(paused_, hold.mode() != HoldMode::Off || settings.get<Id::ChMode>() == "cool");
    if (was_paused && !paused_ && take_over_ == TakeOver::Nothing) {
        count_as_done(settings, storage, applies_in_time() ? paused_at_s_ : unix_s);
        if (applies_in_time()) {
            search(settings, unix_s);  // not only at the next check: a point may come before it
        }
    }
    if (paused_) {
        paused_at_s_ = unix_s;
    }
}

[[gnu::noinline]] void Schedule::count_as_done(settings::Settings& settings, const PlanStorage& storage,
                                               std::int64_t unix_s) {
    const TimeZone zone = zone_of(settings);
    if (!is_year_2017_or_later(zone, unix_s) || was_set_back(unix_s)) {
        return;
    }
    if (const std::optional<Point> point = point_in_force(settings.get<Id::Schedule>(), zone, unix_s, fixes_)) {
        remember(*point, settings, storage);
    }
}

void Schedule::want(TakeOver wish) {
    take_over_ = std::max(take_over_, wish);
}

/// Does with the point in force what is wanted, as soon as the clock is set. During a hold its value is the one that
/// comes back at the end; in the mode cool nothing is applied.
void Schedule::take_over(settings::Settings& settings, Hold& hold, const PlanStorage& storage, std::int64_t unix_s) {
    if (take_over_ == TakeOver::Nothing) {
        return;
    }
    const TimeZone zone = zone_of(settings);
    if (!is_year_2017_or_later(zone, unix_s)) {
        return;
    }
    const TakeOver wish = std::exchange(take_over_, TakeOver::Nothing);
    const std::optional<Point> point = point_in_force(settings.get<Id::Schedule>(), zone, unix_s, fixes_);
    if (!point.has_value() || (wish != TakeOver::Apply && was_set_back(unix_s))) {
        return;
    }
    if (is_applied_for(wish, *point)) {
        if (hold.mode() != HoldMode::Off) {
            hold.replace_previous(*point, settings, storage);
        } else if (!paused_) {
            apply(settings, point->value_c);
        }
    }
    // As long as the storage has not taken a hold, it still has the target of before the point.
    if (hold.mode() == HoldMode::Off || hold.is_stored()) {
        remember(*point, settings, storage);
    }
}

bool Schedule::is_applied_for(TakeOver wish, const Point& point) const {
    const bool is_unknown = wish == TakeOver::ApplyIfMissed && !last_point_.has_value();
    return wish == TakeOver::Apply || (point != last_point_ && !is_unknown);
}

void Schedule::search(const settings::Settings& settings, std::int64_t unix_s) {
    if (!is_clock_set(settings, unix_s)) {
        return;
    }
    const std::optional<Point> found = find_next(settings, unix_s);
    next_ = found.value_or(Point());
    phase_ = found.has_value() ? Phase::Waiting : Phase::NoPoint;
}

/// The next point that has not been applied yet.
[[gnu::noinline]] std::optional<Point> Schedule::find_next(const settings::Settings& settings,
                                                           std::int64_t unix_s) const {
    const TimeZone zone = zone_of(settings);
    const std::string_view text = settings.get<Id::Schedule>();
    const std::optional<Point> found = schedule::next_point(text, zone, unix_s, fixes_);
    if (!found.has_value() || !is_done(*found, unix_s)) {
        return found;
    }
    return schedule::next_point(text, zone, last_point_.value_or(*found).unix_s + kSecondsPerMinute, fixes_);
}

NextPoint Schedule::next_point(const settings::Settings& settings, std::int64_t unix_s) const {
    if (!is_in_use(settings) || !is_clock_set(settings, unix_s)) {
        return {};
    }
    const bool is_known = phase_ == Phase::Waiting && next_.unix_s > unix_s;
    std::optional<Point> point = is_known ? next_ : find_next(settings, unix_s);
    if (!point.has_value()) {
        return {.state = NextPoint::State::None, .point = {}};
    }
    if (fixes_.setpoint_within_limits) {
        point->value_c = settings::target_of_point(settings, point->value_c);
    }
    return {.state = NextPoint::State::Known, .point = *point};
}

bool Schedule::starts_early(const settings::Settings& settings, std::int64_t unix_s) const {
    const std::optional<Point> point = optimum_start_.running_for();
    return point.has_value() && unix_s <= point->unix_s && !paused_ && settings.get<Id::OptStart>() &&
           next_point(settings, unix_s).state == NextPoint::State::Known;
}

/// True if the clock shows an earlier time than when the last point was applied. A point more than a day ahead comes
/// from a clock that was wrong and does not count.
bool Schedule::was_set_back(std::int64_t unix_s) const {
    return last_point_.has_value() && last_point_->unix_s > unix_s && last_point_->unix_s <= unix_s + kSecondsPerDay;
}

/// True if the point must not come again: it is the last one, or an earlier one after the clock was set back.
bool Schedule::is_done(const Point& point, std::int64_t unix_s) const {
    return fixes_.point_applied_once &&
           (point == last_point_ || (was_set_back(unix_s) && point.unix_s < last_point_.value_or(point).unix_s));
}

void Schedule::wait(settings::Settings& settings, const PlanStorage& storage, const Surroundings& surroundings) {
    if (is_time_for_early_start(settings, surroundings)) {
        apply(settings, next_.value_c);
        phase_ = Phase::Search;
    }
    // In the second of the point itself the original does not apply it yet (vectors 03-schedule.json), ours does: see
    // apply_if_due().
    if (surroundings.unix_s > next_.unix_s) {
        apply(settings, next_.value_c);
        remember(next_, settings, storage);
        phase_ = Phase::Search;
    }
}

[[gnu::noinline]] bool Schedule::is_time_for_early_start(const settings::Settings& settings,
                                                         const Surroundings& surroundings) {
    const float value_c =
        fixes_.setpoint_within_limits ? settings::target_of_point(settings, next_.value_c) : next_.value_c;
    return optimum_start_.check({
        .enabled = settings.get<Id::OptStart>() && (surroundings.room_known || !fixes_.early_start_needs_room_value),
        .now_s = surroundings.unix_s,
        .next = next_,
        .target_c = value_c,
        .setpoint_c = settings.get<Id::RoomSp>(),
        .room_c = surroundings.room_c,
        .on_fallback = surroundings.on_fallback,
        .is_corrected = surroundings.is_corrected,
        .outside_c = surroundings.outside_c,
        .most_minutes = settings.get<Id::MaxPreheatMin>(),
    });
}

[[gnu::noinline]] void Schedule::apply(settings::Settings& settings, float value_c) const {
    settings.set<Id::RoomSp>(fixes_.setpoint_within_limits ? settings::target_of_point(settings, value_c) : value_c);
}

[[gnu::noinline]] void Schedule::remember(const Point& point, settings::Settings& settings,
                                          const PlanStorage& storage) {
    if (point == last_point_) {
        return;
    }
    last_point_ = point;
    if (fixes_.missed_point_applied) {
        // If one of these fails, the point in force is applied once more after a restart, unless none was ever stored.
        if (fixes_.target_stored_at_once && !settings::save_if_changed(Id::RoomSp, settings, storage.settings())) {
            return;
        }
        static_cast<void>(write_number(storage.ours(), our_entries::kPointTime, point.unix_s));
        static_cast<void>(write_number(storage.ours(), our_entries::kPointValue, point.value_c));
    }
}

}  // namespace ot3::schedule
