#pragma once

#include <cstdint>

#include "ot3/hold.h"
#include "ot3/plan_storage.h"
#include "ot3/schedule.h"
#include "ot3/schedule_deviations.h"
#include "ot3/settings.h"
#include "ot3/settings_refusal.h"

namespace ot3::schedule {

/// The weekly schedule and the hold together: everything that moves the room setpoint by itself. Whoever starts a hold
/// or sets the setpoint from outside (page, MQTT, display) does it here, because the schedule first has to apply what
/// is due, see ScheduleDeviations::point_applied_in_time. A restored backup and the console change only the setting.
class RoomSchedule {
public:
    /// Create it after the settings were loaded. `storage`, with the namespace `ot-hold` of the original, has to live
    /// as long. A hold from before the restart goes on.
    RoomSchedule(const settings::Settings& settings, const PlanStorage& storage, const ScheduleDeviations& fixes);

    /// Call it in every pass of the main loop. Once an hour it puts the learned warm-up rate into the setting LearnM0
    /// (spec 04b, 4.1).
    void pass(settings::Settings& settings, const Surroundings& surroundings);

    /// Starts, replaces or ends a hold, see Hold::request() and read_hold_request().
    [[nodiscard]] settings::Refusal request(const HoldRequest& wanted, settings::Settings& settings,
                                            std::int64_t unix_s);
    /// A setpoint from outside, already within its limits. Another one than that of the hold ends the hold, see
    /// ScheduleDeviations::setpoint_ends_hold_at_once.
    void set_setpoint(float value_c, settings::Settings& settings, std::int64_t unix_s);

    [[nodiscard]] const Hold& hold() const { return hold_; }
    /// See Schedule::minutes_per_k().
    [[nodiscard]] float minutes_per_k() const { return schedule_.minutes_per_k(); }
    /// See Schedule::starts_early(), as of the last pass. For control::SourceReadings::early_start.
    [[nodiscard]] bool starts_early() const { return starts_early_; }
    /// "Reset learned values": the warm-up rate, here and in the setting LearnM0.
    void forget_learned_rate(settings::Settings& settings);

    /// The next point ahead of the clock (docs/design-decisions.md, 70), also while the schedule itself still searches
    /// for it, and during a hold, although that one passes without acting. It may go through the whole text, so do not
    /// call it in every pass.
    [[nodiscard]] NextPoint next_point(const settings::Settings& settings, std::int64_t unix_s) const {
        return schedule_.next_point(settings, unix_s);
    }

private:
    void keep_learned_rate(settings::Settings& settings) const;

    PlanStorage storage_;
    Hold hold_;
    Schedule schedule_;
    std::uint32_t rate_kept_ms_ = 0;
    bool starts_early_ = false;
};

}  // namespace ot3::schedule
