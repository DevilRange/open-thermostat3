#include <doctest/doctest.h>

#include <initializer_list>
#include <string>

#include "ot3/schedule_deviations.h"
#include "schedule_house.h"
#include "settings_original.h"

/// Every correction of the hold, and the limits of the room setpoint: with it the right thing happens, without it (all
/// others on) not.
namespace {

using namespace ot3::test;
using ot3::schedule::HoldMode;
using ot3::schedule::ScheduleDeviations;
using ot3::settings::Id;
using ot3::settings::Refusal;

constexpr const char* kWeek =
    R"({"mo":[{"t":"06:00","v":21.5},{"t":"08:00","v":18},{"t":"17:00","v":22},{"t":"22:30","v":16}]})";

/// Runs to a time on Monday, beginning before the point of 06:00.
void run_to(House& house, std::int64_t second_of_day) {
    house.run_until(kMonday + second_of_day);
}

constexpr std::int64_t kBefore6 = kMonday + (5 * kHour) + (50 * kMinute);

TEST_CASE("B37: without a clock a hold ends after its time") {
    for (const bool fixed : {true, false}) {
        CAPTURE(fixed);
        House house(fixed ? ScheduleDeviations{} : all_but(&ScheduleDeviations::hold_ends_without_clock), kBefore6,
                    kWeek);
        house.clock_is_set = false;
        house.set_room(20.0F);
        CHECK(house.request(R"({"mode":"boost","minutes":60})") == Refusal::None);
        house.run(59 * kMinute);
        CHECK(house.room_setpoint() == 22.0F);
        house.run(2 * kMinute);
        CHECK(house.room_setpoint() == (fixed ? 20.0F : 22.0F));
    }
}

TEST_CASE("B37: restarts do not begin it anew") {
    House house({}, kBefore6, kWeek);
    house.clock_is_set = false;
    house.set_room(20.0F);
    CHECK(house.request(R"({"mode":"boost","minutes":60})") == Refusal::None);
    for (int i = 0; i < 3; ++i) {
        house.run(16 * kMinute);  // 15 of them are remembered
        CHECK(house.room_setpoint() == 22.0F);
        house.restart(kMinute);
    }
    house.run(14 * kMinute);
    CHECK(house.room_setpoint() == 22.0F);
    house.run(2 * kMinute);
    CHECK(house.room_setpoint() == 20.0F);
}

TEST_CASE("B37: without a clock a second hold has its whole time too") {
    House house({}, kBefore6, kWeek);
    house.clock_is_set = false;
    CHECK(house.request(R"({"mode":"boost","minutes":60})") == Refusal::None);
    house.run(10 * kMinute);
    CHECK(house.request(R"({"mode":"off"})") == Refusal::None);
    house.run(40 * kMinute);
    CHECK(house.request(R"({"mode":"boost","minutes":60})") == Refusal::None);
    house.run(59 * kMinute);
    CHECK(house.hold().mode() == HoldMode::Boost);
    house.run(2 * kMinute);
    CHECK(house.hold().mode() == HoldMode::Off);
}

TEST_CASE("B37: the clock is lost by a power cut") {
    House house({}, kMonday + (8 * kHour) - kMinute, kWeek);
    run_to(house, (9 * kHour) + kMinute);
    CHECK(house.request(R"({"mode":"boost","minutes":60})") == Refusal::None);
    house.run(30 * kMinute);
    house.clock_is_set = false;
    house.restart(kMinute);
    house.run(29 * kMinute);
    CHECK(house.room_setpoint() == 20.0F);
    SUBCASE("it stays lost") {
        house.run(17 * kMinute);  // at most 15 minutes too long
        CHECK(house.room_setpoint() == 18.0F);
        CHECK(house.hold().mode() == HoldMode::Off);
    }
    SUBCASE("it comes back: the end is the one that was chosen") {
        house.clock_is_set = true;
        house.run(5);
        CHECK(house.hold().mode() == HoldMode::Off);
    }
}

TEST_CASE("B37: the clock is set back during a hold and then lost: no more time than was asked for") {
    House house({}, kMonday + (9 * kHour), kWeek);
    house.run(kMinute);
    CHECK(house.request(R"({"mode":"boost","minutes":60})") == Refusal::None);
    house.run(10 * kMinute);
    house.clock_ahead_s = -5 * kHour;
    house.run(kMinute);
    house.clock_is_set = false;
    house.run(48 * kMinute);
    CHECK(house.hold().mode() == HoldMode::Boost);
    house.run(3 * kMinute);
    CHECK(house.hold().mode() == HoldMode::Off);
}

TEST_CASE("a new setpoint during a hold stays, however soon the hold is ended or replaced after or before it") {
    constexpr const char* kOff = R"({"mode":"off"})";
    constexpr const char* kBoost = R"({"mode":"boost","minutes":60})";
    constexpr ScheduleDeviations kOld = all_but(&ScheduleDeviations::setpoint_ends_hold_at_once);
    for (const std::int64_t seconds_between : {0, 1, 5}) {
        for (const bool fixed : {true, false}) {
            CAPTURE(seconds_between);
            CAPTURE(fixed);
            const ScheduleDeviations fixes = fixed ? ScheduleDeviations{} : kOld;
            const auto with_boost = [&fixes](const auto& then) {
                House house(fixes, kMonday + (9 * kHour), "{}");
                house.pass_every_s = 1;
                house.set_room(20.0F);
                CHECK(house.request(kBoost) == Refusal::None);
                house.run(10);
                CHECK(house.room_setpoint() == 22.0F);
                then(house);
                const float at_once_c = house.room_setpoint();
                house.run(kMinute);
                CHECK(house.room_setpoint() == at_once_c);
                return at_once_c;
            };
            const bool is_seen = fixed || seconds_between > 0;
            const float then_off_c = with_boost([seconds_between](House& house) {
                house.set_room(24.5F);
                house.run(seconds_between);
                CHECK(house.request(kOff) == Refusal::None);
                CHECK(house.hold().mode() == HoldMode::Off);
            });
            CHECK(then_off_c == (is_seen ? 24.5F : 20.0F));
            const float then_boost_c = with_boost([seconds_between](House& house) {
                house.set_room(24.5F);
                house.run(seconds_between);
                CHECK(house.request(kBoost) == Refusal::None);
            });
            CHECK(then_boost_c == (is_seen ? 26.5F : 22.0F));
            const float off_first_c = with_boost([seconds_between](House& house) {
                CHECK(house.request(kOff) == Refusal::None);
                house.run(seconds_between);
                house.set_room(24.5F);
            });
            CHECK(off_first_c == 24.5F);
        }
    }
}

TEST_CASE("the setpoint of the hold itself does not end it") {
    House house({}, kMonday + (9 * kHour), "{}");
    house.set_room(20.0F);
    CHECK(house.request(R"({"mode":"boost","minutes":60})") == Refusal::None);
    house.set_room(22.04F);
    CHECK(house.hold().mode() == HoldMode::Boost);
    house.set_room(22.1F);
    CHECK(house.hold().mode() == HoldMode::Off);
    CHECK(house.room_setpoint() == 22.1F);
}

TEST_CASE("B37: a time that was left before a visit to the original does not count for its hold") {
    for (const bool clock_is_set : {true, false}) {
        CAPTURE(clock_is_set);
        House house({}, kMonday + (9 * kHour), kWeek);
        house.clock_is_set = clock_is_set;
        CHECK(house.request(R"({"mode":"boost","minutes":20})") == Refusal::None);
        house.run(10 * kMinute);
        REQUIRE(house.storage.ours.entries.contains("holdLeft"));
        // The original replaces the hold and knows nothing of our entry.
        const std::int64_t start_s = clock_is_set ? house.clock_s : 0;
        house.storage.put("mode", std::uint8_t{2});
        house.storage.put("temp", 16.0F);
        house.storage.put("until", clock_is_set ? start_s + (5 * kHour) : std::int64_t{0});
        house.storage.put("start", start_s);
        house.storage.put("pend", static_cast<std::uint32_t>(clock_is_set ? 0 : 5 * kHour));
        house.settings.set<Id::RoomSp>(16.0F);
        house.clock_is_set = false;
        house.restart(0);
        house.run((5 * kHour) - kMinute);
        CHECK(house.hold().mode() == HoldMode::Away);
        house.run(2 * kMinute);
        CHECK(house.hold().mode() == HoldMode::Off);
    }
}

TEST_CASE("B37: the time that was left counts only if start and end are still the same") {
    // 20 minutes, stored at the start; 10 minutes later the original has moved one of both times.
    struct Moved {
        std::int64_t start_s;
        std::int64_t end_s;
        std::int64_t whole_minutes;
    };
    for (const Moved& moved : {Moved{0, 0, 20}, Moved{0, kHour, 80}, Moved{-kHour, 0, 80}}) {
        CAPTURE(moved.whole_minutes);
        House house({}, kMonday + (9 * kHour), kWeek);
        const std::int64_t start_s = house.clock_s;
        CHECK(house.request(R"({"mode":"boost","minutes":20})") == Refusal::None);
        house.run(10 * kMinute);
        house.storage.put("start", start_s + moved.start_s);
        house.storage.put("until", start_s + (20 * kMinute) + moved.end_s);
        house.clock_is_set = false;
        house.restart(0);
        house.run((moved.whole_minutes - 1) * kMinute);
        CHECK(house.hold().mode() == HoldMode::Boost);
        house.run(2 * kMinute);
        CHECK(house.hold().mode() == HoldMode::Off);
    }
}

TEST_CASE("the seconds that are left, with and without a clock") {
    House house({}, kMonday + (9 * kHour), "{}");
    house.pass_every_s = 1;
    CHECK_FALSE(house.hold().left_s().has_value());
    CHECK(house.request(R"({"mode":"away"})") == Refusal::None);
    house.run(5);
    CHECK_FALSE(house.hold().left_s().has_value());  // no end

    for (const bool clock_is_set : {true, false}) {
        CAPTURE(clock_is_set);
        house.clock_is_set = clock_is_set;
        CHECK(house.request(R"({"mode":"boost","minutes":20})") == Refusal::None);
        CHECK(house.hold().left_s() == 20U * 60);
        house.run(61);
        CHECK(house.hold().left_s() == (20U * 60) - 60);
        house.clock_is_set = !clock_is_set;  // the clock is lost, or it comes
        house.run(60);
        CHECK(house.hold().left_s().value_or(0) == doctest::Approx((20 * 60) - 120).epsilon(0.002));
        house.run((18 * kMinute) + 5);
        CHECK(house.hold().mode() == HoldMode::Off);
        CHECK_FALSE(house.hold().left_s().has_value());
    }

    house.clock_is_set = true;
    CHECK(house.request(R"({"mode":"boost","minutes":20})") == Refusal::None);
    house.clock_ahead_s = -kHour;  // corrected: the end stays where it is
    house.run(1);
    CHECK(house.hold().left_s() == 80U * 60);
}

TEST_CASE("B37: a hold of the original goes on") {
    for (const bool started_known : {true, false}) {
        CAPTURE(started_known);
        House house({}, kMonday + (9 * kHour), kWeek);
        house.storage.put("mode", std::uint8_t{1});
        house.storage.put("temp", 23.0F);
        house.storage.put("revert", 19.0F);
        house.storage.put("until", house.clock_s + (30 * kMinute));
        house.storage.put("start", started_known ? house.clock_s - (30 * kMinute) : 0);
        house.set_room(23.0F);
        house.clock_is_set = false;
        house.restart(0);
        CHECK(house.hold().left_s().has_value() == started_known);
        house.run(59 * kMinute);
        CHECK(house.room_setpoint() == 23.0F);
        house.run(2 * kMinute);
        CHECK(house.room_setpoint() == (started_known ? 19.0F : 23.0F));
        house.clock_is_set = true;
        house.run(kMinute);
        CHECK(house.hold().mode() == HoldMode::Off);
    }
}

TEST_CASE("B37: a hold without an end never ends, with or without a clock") {
    House house({}, kMonday + (9 * kHour), "{}");
    house.clock_is_set = false;
    CHECK(house.request(R"({"mode":"away"})") == Refusal::None);
    house.run(2 * kDay);
    house.restart(kMinute);
    house.run(kDay);
    CHECK(house.hold().mode() == HoldMode::Away);
}

TEST_CASE("B38: in the mode cool a hold is refused with a message") {
    for (const bool fixed : {true, false}) {
        CAPTURE(fixed);
        House house(fixed ? ScheduleDeviations{} : all_but(&ScheduleDeviations::refused_hold_told), kBefore6, kWeek);
        REQUIRE(house.settings.set(Id::ChMode, "cool"));
        const Refusal refusal = house.request(R"({"mode":"boost"})");
        CHECK(text_of(refusal) == (fixed ? "hold not available (cool mode or unusable setpoint)" : "OK"));
        CHECK(house.hold().mode() == HoldMode::Off);
        CHECK(house.request(R"({"mode":"off"})") == Refusal::None);
    }
}

TEST_CASE("B60 and 59: values of the schedule stay within the room limits, above 30 the default counts") {
    for (const bool fixed : {true, false}) {
        CAPTURE(fixed);
        House house(fixed ? ScheduleDeviations{} : all_but(&ScheduleDeviations::setpoint_within_limits), kBefore6,
                    R"({"mo":[{"t":"06:00","v":45},{"t":"08:00","v":-3}]})");
        run_to(house, 7 * kHour);
        CHECK(house.room_setpoint() == (fixed ? 21.0F : 45.0F));
        house.restart(kMinute);
        house.run(kMinute);
        CHECK(house.room_setpoint() == (fixed ? 21.0F : 45.0F));
        run_to(house, 9 * kHour);
        CHECK(house.room_setpoint() == (fixed ? 5.0F : -3.0F));
    }
}

TEST_CASE("B60: an early start for a value above the limit begins once") {
    House house({}, kBefore6, R"({"mo":[{"t":"00:00","v":18},{"t":"08:00","v":28}]})");
    house.settings.set<Id::OptStart>(true);
    house.settings.set<Id::RoomSpMax>(24);
    run_to(house, 7 * kHour);
    CHECK(house.room_setpoint() == 24.0F);
    house.run(20 * kMinute);
    CHECK(house.room_setpoint() == 24.0F);
}

/// 16 degrees since a point, then away over a change of summer time.
struct SummerTimeCase {
    const char* schedule;
    std::int64_t begin_s;
    std::int64_t end_s;
    float right_c;
    float original_c;
};

TEST_CASE("B148: the end of a hold puts back the right value also after a change of summer time") {
    constexpr std::int64_t kSunday29March = 1774738800;      // 2026-03-29 00:00 in Berlin, UTC+1
    constexpr std::int64_t kSaturday24October = 1792792800;  // 2026-10-24 00:00 in Berlin, UTC+2
    for (const SummerTimeCase& run : {
             SummerTimeCase{R"({"su":[{"t":"22:00","v":16}]})", kSunday29March + (11 * kHour),
                            kSunday29March + (23 * kHour) + (30 * kMinute), 16.0F, 21.0F},
             SummerTimeCase{R"({"fr":[{"t":"17:15","v":16}]})", kSaturday24October + (12 * kHour),
                            kSaturday24October + (48 * kHour) + (30 * kMinute), 21.0F, 16.0F},
             SummerTimeCase{R"({"su":[{"t":"02:30","v":16}]})", kSunday29March + kHour,
                            kSunday29March + (2 * kHour) + (10 * kMinute), 21.0F, 16.0F},
         }) {
        CAPTURE(run.schedule);
        for (const bool fixed : {true, false}) {
            CAPTURE(fixed);
            House house(fixed ? ScheduleDeviations{} : all_but(&ScheduleDeviations::days_by_calendar), run.begin_s,
                        run.schedule);
            REQUIRE(house.settings.set(Id::Tz, "CET-1CEST,M3.5.0,M10.5.0/3"));
            house.run(kMinute);
            house.set_room(21.0F);
            CHECK(house.request(R"({"mode":"away"})") == Refusal::None);
            house.run_until(run.end_s);
            CHECK(house.request(R"({"mode":"off"})") == Refusal::None);
            CHECK(house.room_setpoint() == (fixed ? run.right_c : run.original_c));
        }
    }
}

}  // namespace
