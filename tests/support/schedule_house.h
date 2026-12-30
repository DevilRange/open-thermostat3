#pragma once

#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>

#include "ot3/hold.h"
#include "ot3/room_schedule.h"
#include "ot3/settings.h"
#include "plan_in_memory.h"

namespace ot3::test {

inline constexpr std::int64_t kMinute = 60;
inline constexpr std::int64_t kHour = 3600;
inline constexpr std::int64_t kDay = 86400;
inline constexpr std::int64_t kMonday = 1767571200;  // 2026-01-05 00:00 UTC

/// A thermostat with schedule and hold that can be restarted; time zone UTC, mode heat, schedule on. The settings are
/// taken over a restart as if they had been saved in time.
class House {
public:
    House(const schedule::ScheduleDeviations& fixes, std::int64_t start_s, std::string_view text)
        : clock_s(start_s), fixes_(fixes) {
        REQUIRE(settings.set(settings::Id::ChMode, "heat"));
        REQUIRE(settings.set(settings::Id::Tz, "UTC0"));
        REQUIRE(settings.set(settings::Id::Schedule, text));
        settings.set<settings::Id::ScheduleEn>(true);
        settings.set<settings::Id::OptStart>(false);
        restart(0);
    }

    /// The power is off for so long.
    void restart(std::int64_t off_s) {
        clock_s += off_s;
        uptime_s_ = 0;
        room_schedule_.emplace(settings, storage, fixes_);
    }

    void run(std::int64_t seconds) {
        for (const std::int64_t end = uptime_s_ + seconds; uptime_s_ < end; uptime_s_ += pass_every_s) {
            pass();
            clock_s += pass_every_s;
        }
    }

    /// Until the clock shows this time.
    void run_until(std::int64_t unix_s) { run(unix_s - clock_s); }

    settings::Refusal request(std::string_view body) {
        const schedule::SentHold sent = schedule::read_hold_request(body, fixes_);
        return sent.refusal == settings::Refusal::None ? room_schedule_->request(sent.request, settings, clock())
                                                       : sent.refusal;
    }

    /// A setpoint from outside.
    void set_room(float value_c) { room_schedule_->set_setpoint(value_c, settings, clock()); }
    [[nodiscard]] const schedule::Hold& hold() const { return room_schedule_->hold(); }
    [[nodiscard]] float minutes_per_k() const { return room_schedule_->minutes_per_k(); }
    void forget_learned_rate() { room_schedule_->forget_learned_rate(settings); }
    [[nodiscard]] schedule::NextPoint next_point() const { return room_schedule_->next_point(settings, clock()); }
    [[nodiscard]] bool starts_early() const { return room_schedule_->starts_early(); }
    [[nodiscard]] float room_setpoint() const { return settings.get<settings::Id::RoomSp>(); }

    settings::Settings settings;
    PlanInMemory storage;
    std::int64_t clock_s;            ///< the true time
    bool clock_is_set = true;        ///< the thermostat knows it
    std::int64_t clock_ahead_s = 0;  ///< the clock of the thermostat is wrong by so much
    float room_c = 20.0F;
    bool room_known = true;
    bool on_fallback = false;   ///< `room_c` comes from the built-in sensor, which stands in for the chosen one
    bool is_corrected = false;  ///< with the learned difference
    std::int64_t pass_every_s = 5;

private:
    /// What the clock of the thermostat shows: the uptime until it is set, as on the ESP32.
    [[nodiscard]] std::int64_t clock() const { return clock_is_set ? clock_s + clock_ahead_s : uptime_s_; }

    void pass() {
        const auto now_ms = static_cast<std::uint32_t>(uptime_s_ * 1000);
        room_schedule_->pass(settings, {.now_ms = now_ms,
                                        .unix_s = clock(),
                                        .room_c = room_known ? room_c : 0.0F,
                                        .room_known = room_known,
                                        .on_fallback = on_fallback,
                                        .is_corrected = is_corrected,
                                        .outside_c = NAN});
    }

    schedule::ScheduleDeviations fixes_;
    std::optional<schedule::RoomSchedule> room_schedule_;
    std::int64_t uptime_s_ = 0;
};

}  // namespace ot3::test
