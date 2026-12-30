#pragma once

namespace ot3::schedule {

/// Confirmed faults of the original in schedule, hold and optimum start that are corrected, each with its own switch
/// (decisions 0005 and 0006; spec 03b, 8). The firmware always uses the defaults. Parity tests switch all of them off
/// and then match the original.
struct ScheduleDeviations {
    /// B30, 3b-1: after a start and after a new schedule text the point in force is applied, unless it is the one that
    /// was applied last, also before the restart. The original waits for the next point; so does ours after a start if
    /// no last point is stored, for example at the very first one (docs/design-decisions.md, 66).
    bool missed_point_applied = true;

    /// B31, 3b-2: a point is applied once. The original applies it again up to 40 s later, over a change by the user.
    bool point_applied_once = true;

    /// B32, 3b-3: switching the schedule on applies the point in force and drops the one that was waited for. In the
    /// original it depends on the past whether a point is applied.
    bool switching_on_applies = true;

    /// B33, 3b-4: a point is started early only once, so a setpoint that is changed after that stays until the point.
    /// The original raises it again at the next check.
    bool one_early_start_per_point = true;

    /// B34, 3b-9: no early start before the first room value. The original calculates with 0 degrees until then.
    bool early_start_needs_room_value = true;

    /// B35, 3b-7: a new time zone moves the waiting point, and the point in force is applied as for B30.
    bool time_zone_acts_at_once = true;

    /// B36, 3b-8: the entries of a day count in the order of their times. The original goes by the order of the text
    /// and never comes to an entry that stands behind a later one.
    bool entries_in_any_order = true;

    /// B148: the point in force is looked for on the days of the calendar, and today up to this second. The original
    /// goes back 24 hours a day, so for a week after a change of summer time a hold can put back the wrong value.
    bool days_by_calendar = true;

    /// B37, 3b-5: without a clock a hold with a duration ends when that much uptime has passed, also across restarts.
    /// The original waits for the clock for ever and begins anew after a restart.
    bool hold_ends_without_clock = true;

    /// A setpoint from outside ends a hold at once. In the original only the next pass sees it, up to a second later:
    /// if the hold is ended or replaced before, the new setpoint is lost (seen in the emulator).
    bool setpoint_ends_hold_at_once = true;

    /// B173: a target that a hold or a schedule point has set is stored together with it, in an order that leaves both
    /// or none after a power cut (hold_storage.cpp). In the original the target follows 5 s later with the settings
    /// (the end of a hold was run in the emulator, its begin only read in the code). A cut in between loses a hold that
    /// has just begun; of one that has ended the target stays, for example the 16 degrees of Away, until the next
    /// schedule point.
    bool target_stored_at_once = true;

    /// B38, 3b-6: a hold in the mode cool is refused with a message. The original answers OK and does nothing.
    bool refused_hold_told = true;

    /// B42, as in SettingsDeviations: a hold is not started from a request that is not complete JSON.
    bool broken_json_refused = true;

    /// B159 (docs/design-decisions.md, 55): a point counts from its time on. It is applied in the first pass from then
    /// on and before a hold or a setpoint from outside, not only at the next check after it, up to 20 s later. In the
    /// original a hold that begins in between puts back the value from before the point, and a setpoint is overwritten.
    /// Acts only together with point_applied_once: without that the point would come again over the setpoint.
    bool point_applied_in_time = true;

    /// B158 (docs/design-decisions.md, 54): a hold takes `temp` and `minutes` also as a text with a number, and a part
    /// of a minute as a full one. What is no number, and minutes below 0, refuse the request. The original counts all
    /// that as not given: a hold with minutes "30" or 30.0 has the usual length, or no end.
    bool hold_numbers_checked = true;

    /// B60 with B86 (docs/design-decisions.md, 20): values of the schedule stay within RoomSpMin and RoomSpMax, and a
    /// hold goes on if these limits move its setpoint. The original takes any value, for example 45 degrees. For a hold
    /// limits the wrong way round count as swapped, as for everybody; in the original a boost to 22 gives 25 with
    /// 25/18. What a stored hold puts back is the default if it is too high, see settings::is_target_too_high().
    bool setpoint_within_limits = true;

    /// B185: the learned warm-up rate follows the setting LearnM0 at once, when a reset or a restored backup changes
    /// it, also to the value that the setting has already. The original looks at the setting only at a start. Until
    /// then it goes on with the old rate and writes that back into the setting within an hour.
    bool learned_values_follow_settings = true;

    /// As in SettingsDeviations: numbers beyond the range of a float count as missing, and so does a stored
    /// number that is not finite. In a new hold the limits of the room setpoint would catch one; in the schedule
    /// nothing else does.
    bool finite_numbers_only = true;
};

}  // namespace ot3::schedule
