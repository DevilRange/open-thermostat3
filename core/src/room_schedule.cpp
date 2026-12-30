#include "ot3/room_schedule.h"

#include "ot3/elapsed.h"

namespace ot3::schedule {

RoomSchedule::RoomSchedule(const settings::Settings& settings, const PlanStorage& storage,
                           const ScheduleDeviations& fixes)
    : storage_(storage), hold_(fixes), schedule_(settings, storage, fixes) {
    hold_.load(settings, storage);
}

void RoomSchedule::pass(settings::Settings& settings, const Surroundings& surroundings) {
    hold_.pass(settings, storage_, surroundings.now_ms, surroundings.unix_s);
    schedule_.pass(settings, hold_, storage_, surroundings);
    starts_early_ = schedule_.starts_early(settings, surroundings.unix_s);
    constexpr std::uint32_t kKeepEveryMs = 3'600'000;
    if (has_elapsed(surroundings.now_ms, rate_kept_ms_, kKeepEveryMs)) {
        rate_kept_ms_ = surroundings.now_ms;
        keep_learned_rate(settings);
    }
}

void RoomSchedule::forget_learned_rate(settings::Settings& settings) {
    schedule_.forget_rate();
    keep_learned_rate(settings);
}

void RoomSchedule::keep_learned_rate(settings::Settings& settings) const {
    settings.set<settings::Id::LearnM0>(schedule_.minutes_per_k());
}

settings::Refusal RoomSchedule::request(const HoldRequest& wanted, settings::Settings& settings, std::int64_t unix_s) {
    schedule_.catch_up(settings, hold_, storage_, unix_s);
    return hold_.request(wanted, settings, storage_, unix_s);
}

void RoomSchedule::set_setpoint(float value_c, settings::Settings& settings, std::int64_t unix_s) {
    schedule_.catch_up(settings, hold_, storage_, unix_s);
    settings.set<settings::Id::RoomSp>(value_c);
    hold_.notice_setpoint(settings, storage_, unix_s);
}

}  // namespace ot3::schedule
