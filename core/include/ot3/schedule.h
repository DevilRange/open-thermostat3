#pragma once

#include <cstdint>
#include <optional>

#include "ot3/hold.h"
#include "ot3/optimum_start.h"
#include "ot3/plan_storage.h"
#include "ot3/schedule_deviations.h"
#include "ot3/schedule_text.h"
#include "ot3/settings.h"

namespace ot3::schedule {

/// What the schedule needs to know besides the settings.
struct Surroundings {
    std::uint32_t now_ms;  ///< uptime
    std::int64_t unix_s;   ///< the clock, also if it was not set yet
    float room_c;          ///< not filtered; 0.0 before the first value, as in the original
    bool room_known;       ///< there was a value since the start
    bool on_fallback;      ///< the built-in sensor stands in for the chosen one (F01)
    bool is_corrected;     ///< it does, and the learned difference is applied
    float outside_c;       ///< NaN = unknown
};

/// For display: what comes next.
struct NextPoint {
    enum class State : std::uint8_t {
        Unknown,  ///< no point will act: the schedule is off, the clock is not set, or the mode is cool
        None,     ///< the schedule has no point that can be used
        Known,
    };
    State state = State::Unknown;
    Point point;  ///< if known: its time, also if an early start comes before it, and the setpoint within the limits

    friend bool operator==(const NextPoint&, const NextPoint&) = default;
};

/// Writes the values of the weekly schedule into the setting RoomSp at their times (spec 03b, 4.2 and 8.1). It does not
/// switch the heating mode. After a restart it knows the learned warm-up rate and the point that was applied last. The
/// storage is that of the hold, `ot-hold`; the original does not look at the entries that are added here.
class Schedule {
public:
    /// Create it after the settings were loaded.
    Schedule(const settings::Settings& settings, const PlanStorage& storage, const ScheduleDeviations& fixes);

    /// Call it in every pass of the main loop, after the pass of the hold.
    void pass(settings::Settings& settings, Hold& hold, const PlanStorage& storage, const Surroundings& surroundings);

    /// Does at once what else the next checks would do: to be called before a hold or a setpoint from outside is taken.
    /// RoomSchedule does that. Nothing happens without ScheduleDeviations::point_applied_in_time.
    void catch_up(settings::Settings& settings, Hold& hold, const PlanStorage& storage, std::int64_t unix_s);

    /// The learned warm-up rate. RoomSchedule stores it; see also ScheduleDeviations::learned_values_follow_settings.
    [[nodiscard]] float minutes_per_k() const { return optimum_start_.minutes_per_k(); }
    /// The room is being warmed up before a schedule point, and nothing has interrupted that. Not the same as
    /// OptimumStart::running(), which stands still during a hold or while the schedule or the early start is off.
    [[nodiscard]] bool starts_early(const settings::Settings& settings, std::int64_t unix_s) const;
    /// See OptimumStart::forget_rate().
    void forget_rate() { optimum_start_.forget_rate(); }

    /// See RoomSchedule::next_point().
    [[nodiscard]] NextPoint next_point(const settings::Settings& settings, std::int64_t unix_s) const;

private:
    enum class Phase : std::uint8_t { Search, NoPoint, Waiting };
    /// What to do with the point in force, in rising order: a later wish does not take back an earlier one.
    enum class TakeOver : std::uint8_t {
        Nothing,
        ApplyIfMissed,  ///< at the start: another one is remembered. With none it is not known whether it was missed
        ApplyIfNew,     ///< another one is remembered, or none
        Apply,
    };

    [[nodiscard]] bool is_running(settings::Settings& settings, Hold& hold, const PlanStorage& storage,
                                  std::int64_t unix_s);
    [[nodiscard]] bool applies_in_time() const { return fixes_.point_applied_in_time && fixes_.point_applied_once; }
    void apply_if_due(settings::Settings& settings, const PlanStorage& storage, std::int64_t unix_s);
    void notice_changes(const settings::Settings& settings);
    void notice_pause(settings::Settings& settings, const Hold& hold, const PlanStorage& storage, std::int64_t unix_s);
    [[nodiscard]] bool is_check_due(std::uint32_t now_ms);
    void count_as_done(settings::Settings& settings, const PlanStorage& storage, std::int64_t unix_s);
    void want(TakeOver wish);
    void take_over(settings::Settings& settings, Hold& hold, const PlanStorage& storage, std::int64_t unix_s);
    void search(const settings::Settings& settings, std::int64_t unix_s);
    [[nodiscard]] std::optional<Point> find_next(const settings::Settings& settings, std::int64_t unix_s) const;
    void wait(settings::Settings& settings, const PlanStorage& storage, const Surroundings& surroundings);
    [[nodiscard]] bool is_time_for_early_start(const settings::Settings& settings, const Surroundings& surroundings);
    void apply(settings::Settings& settings, float value_c) const;
    void remember(const Point& point, settings::Settings& settings, const PlanStorage& storage);
    [[nodiscard]] bool was_set_back(std::int64_t unix_s) const;
    [[nodiscard]] bool is_done(const Point& point, std::int64_t unix_s) const;
    [[nodiscard]] bool is_applied_for(TakeOver wish, const Point& point) const;

    ScheduleDeviations fixes_;
    Phase phase_ = Phase::Search;
    TakeOver take_over_ = TakeOver::Nothing;
    bool was_on_;
    bool paused_ = false;           ///< by a hold or the mode cool, when it was last looked at
    std::int64_t paused_at_s_ = 0;  ///< the last time that it was paused
    Point next_;
    std::optional<Point> last_point_;  ///< the point that was applied last, or counts as done
    std::optional<std::uint32_t> last_check_ms_;
    std::uint32_t seen_revision_;
    OptimumStart optimum_start_;
};

/// The time zone of the setting Tz, UTC if it is not a rule.
[[nodiscard]] TimeZone zone_of(const settings::Settings& settings);

/// For the schedule the clock counts from 2017 on; before that it was not set yet.
[[nodiscard]] bool is_year_2017_or_later(const TimeZone& zone, std::int64_t unix_s);

}  // namespace ot3::schedule
