#include "ot3/legionella_run.h"

#include "ot3/elapsed.h"

namespace ot3::control {

void LegionellaRun::apply(const HotWaterSettings& settings) {
    const bool is_same_program = settings.legionella_boost == settings_.legionella_boost &&
                                 settings.legionella_weekday == settings_.legionella_weekday;
    is_owed_ = is_owed_ && is_same_program;
    settings_ = settings;
}

LegionellaRun::Check LegionellaRun::check(std::uint32_t now_ms, const LocalTime& time,
                                          const HotWaterAbilities& boiler) {
    constexpr std::uint32_t kCheckMs = 60'000;
    if (last_check_ms_.has_value() && !has_elapsed(now_ms, *last_check_ms_, kCheckMs)) {
        return Check::Nothing;
    }
    last_check_ms_ = now_ms;
    if (!is_due(time)) {
        return Check::Nothing;
    }
    if (waits_for_boiler_ && boiler.is_lost) {
        is_owed_ = true;
        return Check::Nothing;
    }
    if (!boiler.has_tank) {
        return Check::Nothing;
    }
    is_owed_ = false;
    // The original keeps the day in 8 signed bits, so from day 128 on it never finds that the run was done (H15).
    last_day_ = day_fits_ ? static_cast<std::int16_t>(time.day_of_year) : static_cast<std::int8_t>(time.day_of_year);
    // The original takes the limit as a signed number, so from 128 on it is too low. With B146 no such limit is stored.
    const auto highest_c = static_cast<std::int8_t>(boiler.highest_setpoint_c);
    const bool possible = boiler.setpoint_writable && highest_c >= kSetpointC;
    return possible ? Check::Due : Check::RefusedByBoiler;
}

bool LegionellaRun::is_due(const LocalTime& time) const {
    constexpr std::uint8_t kHour = 2;
    const bool right_day = time.weekday == settings_.legionella_weekday || is_owed_;
    const bool right_time = time.valid && right_day && time.hour == kHour;
    return settings_.legionella_boost && right_time && last_day_ != time.day_of_year;
}

}  // namespace ot3::control
