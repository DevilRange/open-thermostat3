#include <doctest/doctest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "ot3/room_schedule.h"
#include "ot3/schedule_deviations.h"
#include "plan_in_memory.h"
#include "schedule_house.h"
#include "settings_original.h"

/// What the original does when a hold, the switch, a new text or a new zone comes between two checks: the examples of
/// spec 03b, 4.2 and 4.6. There are no vectors for them.
namespace {

using namespace ot3::test;
using ot3::settings::Id;
using ot3::settings::Refusal;

constexpr const char* kTwoPoints = R"({"mo":[{"t":"08:00","v":18},{"t":"22:00","v":16}]})";
constexpr const char* kWarmAt8 = R"({"mo":[{"t":"08:00","v":21}]})";

/// Seconds since midnight on Monday.
constexpr std::int64_t at(std::int64_t hours, std::int64_t minutes, std::int64_t seconds = 0) {
    return (hours * kHour) + (minutes * kMinute) + seconds;
}

/// The original with a pass every second, since 05:00 on Monday, setpoint 20.
struct Original : House {
    explicit Original(std::string_view text) : House(kScheduleAsTheOriginal, kMonday + at(5, 0), text) {
        pass_every_s = 1;
        set_room(20.0F);
    }
    /// The setpoint after the pass of this second.
    float setpoint_at(std::int64_t second_of_day) {
        run_until(kMonday + second_of_day + 1);
        return room_setpoint();
    }
};

TEST_CASE("the user ends a hold in the minute of a point: the point comes once more, 20 s later") {
    Original house(kTwoPoints);
    house.setpoint_at(at(7, 55));
    CHECK(house.request(R"({"mode":"boost"})") == Refusal::None);
    house.setpoint_at(at(8, 0, 44));
    house.set_room(23.0F);
    CHECK(house.setpoint_at(at(8, 1, 4)) == 23.0F);
    CHECK(house.setpoint_at(at(8, 1, 5)) == 18.0F);
}

TEST_CASE("the user ends a hold after the minute of a point: the point is over") {
    Original house(kTwoPoints);
    house.setpoint_at(at(7, 55));
    CHECK(house.request(R"({"mode":"boost"})") == Refusal::None);
    house.setpoint_at(at(8, 1, 4));
    house.set_room(23.0F);
    CHECK(house.setpoint_at(at(21, 59)) == 23.0F);
    CHECK(house.setpoint_at(at(22, 1)) == 16.0F);
}

TEST_CASE("switched on again after a point: it is applied in that second") {
    for (const bool new_text : {true, false}) {
        CAPTURE(new_text);
        Original house(kTwoPoints);
        house.setpoint_at(at(7, 55));
        house.settings.set<Id::ScheduleEn>(false);
        house.setpoint_at(at(8, 10));
        if (new_text) {
            REQUIRE(house.settings.set(Id::Schedule, R"({"mo":[{"t":"08:00","v":19},{"t":"12:00","v":17}]})"));
        }
        CHECK(house.setpoint_at(at(8, 50, 6)) == 20.0F);
        house.settings.set<Id::ScheduleEn>(true);
        CHECK(house.setpoint_at(at(8, 50, 7)) == (new_text ? 20.0F : 18.0F));
        CHECK(house.setpoint_at(at(11, 59)) == (new_text ? 20.0F : 18.0F));
        CHECK(house.setpoint_at(at(12, 1)) == (new_text ? 17.0F : 18.0F));
    }
}

TEST_CASE("switched on for the first time in the minute of a point: the first check comes 20 s later, too late") {
    Original house(kTwoPoints);
    house.settings.set<Id::ScheduleEn>(false);
    house.setpoint_at(at(8, 0, 44));
    house.settings.set<Id::ScheduleEn>(true);
    CHECK(house.setpoint_at(at(8, 30)) == 20.0F);
}

/// An early start for 08:00 = 21 from 06:45 on: 2.5 K at 30 minutes per kelvin.
struct WarmUp : Original {
    WarmUp() : Original(kWarmAt8) {
        settings.set<Id::OptStart>(true);
        settings.set<Id::MaxPreheatMin>(120);
        set_room(18.0F);
        room_c = 18.5F;
        CHECK(setpoint_at(at(6, 44, 59)) == 18.0F);
        CHECK(setpoint_at(at(6, 45, 20)) == 21.0F);
    }
};

TEST_CASE("an early start keeps its own target and end when the text changes") {
    WarmUp house;
    house.setpoint_at(at(6, 59, 59));
    REQUIRE(house.settings.set(Id::Schedule, R"({"mo":[{"t":"09:00","v":24}]})"));
    CHECK(house.setpoint_at(at(8, 0, 20)) == 21.0F);
    CHECK(house.setpoint_at(at(8, 0, 59)) == 24.0F);
}

TEST_CASE("after an early start that the user has ended another one begins at the next check") {
    WarmUp house;
    house.setpoint_at(at(7, 9, 59));
    house.set_room(17.0F);
    house.setpoint_at(at(7, 10, 0));
    CHECK(house.setpoint_at(at(7, 10, 40)) == 21.0F);
}

TEST_CASE("after an early start the next point is searched again, in the zone of now") {
    Original house(kWarmAt8);
    REQUIRE(house.settings.set(Id::Tz, "CET-1"));  // it is 06:00 there
    house.settings.set<Id::OptStart>(true);
    house.set_room(18.0F);
    house.room_c = 19.0F;  // 60 minutes
    CHECK(house.setpoint_at(at(5, 1)) == 18.0F);
    REQUIRE(house.settings.set(Id::Tz, "EET-2"));  // the point that is waited for stays at 08:00 CET
    CHECK(house.setpoint_at(at(5, 59, 59)) == 18.0F);
    CHECK(house.setpoint_at(at(6, 2)) == 21.0F);
    house.setpoint_at(at(6, 8));
    house.set_room(17.0F);  // 08:08 EET: the next point is a week away
    CHECK(house.setpoint_at(at(9, 0)) == 17.0F);
}

TEST_CASE("what an early start learns") {
    WarmUp house;
    house.setpoint_at(at(7, 30));
    house.settings.set<Id::OptStart>(false);  // it stands still, but its time runs on
    house.setpoint_at(at(8, 20));
    house.room_c = 21.0F;
    house.setpoint_at(at(8, 30));
    CHECK(house.minutes_per_k() == 30.0F);
    house.settings.set<Id::OptStart>(true);
    house.setpoint_at(at(8, 31));
    CHECK(house.minutes_per_k() == doctest::Approx(32.4).epsilon(0.01));
}

/// Warm again at 07:35: 50 minutes for 2.5 K, so 0.8 x 30 + 0.2 x 20 = 28 (spec 03b, 4.6).
struct Learned : WarmUp {
    Learned() {
        setpoint_at(at(7, 35));
        room_c = 21.0F;
        setpoint_at(at(7, 36));
        CHECK(minutes_per_k() == doctest::Approx(28.0).epsilon(0.01));
    }
    [[nodiscard]] float stored() const { return settings.get<Id::LearnM0>(); }
};

TEST_CASE("the learned rate is stored once an hour, counted from the start, and outlasts a restart (spec 04b, 4.1)") {
    Learned house;  // on since 05:00
    house.setpoint_at(at(7, 59, 59));
    CHECK(house.stored() == 30.0F);
    house.setpoint_at(at(8, 0, 0));
    CHECK(house.stored() == house.minutes_per_k());
    const float learned = house.stored();
    house.restart(kMinute);
    CHECK(house.minutes_per_k() == learned);
    house.setpoint_at(at(10, 0));
    CHECK(house.stored() == learned);
}

TEST_CASE("the learned rate is stored every hour, also while the millisecond counter wraps") {
    constexpr std::uint32_t kHourMs = 3'600'000;
    constexpr std::uint32_t kPassEveryMs = 10'000;
    constexpr std::uint32_t kStartMs = 0U - (3 * kHourMs) - 1'230'000;  // the counter wraps between two of them
    constexpr float kNothingLearned = 5.0F;                             // a pass that stores makes 30 of it
    ot3::settings::Settings settings;
    PlanInMemory storage;
    ot3::schedule::RoomSchedule plan(settings, storage, {});
    std::vector<std::uint32_t> stored_ms;
    for (std::uint32_t passed_ms = 0; passed_ms < 8 * kHourMs; passed_ms += kPassEveryMs) {
        settings.set<Id::LearnM0>(kNothingLearned);
        plan.pass(settings, {.now_ms = kStartMs + passed_ms,
                             .unix_s = 0,
                             .room_c = 0.0F,
                             .room_known = false,
                             .on_fallback = false,
                             .is_corrected = false,
                             .outside_c = NAN});
        if (settings.get<Id::LearnM0>() != kNothingLearned) {
            stored_ms.push_back(kStartMs + passed_ms);
        }
    }
    REQUIRE(stored_ms.size() == 8);
    for (std::size_t i = 1; i < stored_ms.size(); ++i) {
        CHECK(stored_ms[i] - stored_ms[i - 1] == kHourMs);
    }
    CHECK(stored_ms.back() < stored_ms.front());
}

TEST_CASE("a rate that was forgotten does not come back with the next hour or a restart (spec 04b, 4.1)") {
    Learned house;
    house.setpoint_at(at(8, 10));
    REQUIRE(house.stored() != 30.0F);
    house.forget_learned_rate();
    CHECK(house.stored() == 30.0F);
    house.setpoint_at(at(9, 10));
    CHECK(house.stored() == 30.0F);
    house.restart(kMinute);
    CHECK(house.minutes_per_k() == 30.0F);
}

TEST_CASE("an early start also learns in the check in which its point is due") {
    WarmUp house;
    house.setpoint_at(at(8, 0, 10));
    house.room_c = 21.0F;  // 75 minutes and 20 seconds for 2.5 K
    house.setpoint_at(at(8, 0, 30));
    CHECK(house.minutes_per_k() == doctest::Approx(30.0 + (0.2 * 0.13)).epsilon(0.002));
    CHECK(house.minutes_per_k() != 30.0F);
}

}  // namespace
