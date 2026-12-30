#include <doctest/doctest.h>

#include <initializer_list>
#include <string>

#include "ot3/schedule_deviations.h"
#include "schedule_house.h"
#include "settings_original.h"

/// Every correction of the schedule and the hold: with it the right thing happens, without it (all others on) not.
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

TEST_CASE("B30: a point that was missed while the power was off is applied") {
    for (const bool fixed : {true, false}) {
        CAPTURE(fixed);
        House house(fixed ? ScheduleDeviations{} : all_but(&ScheduleDeviations::missed_point_applied), kBefore6, kWeek);
        run_to(house, 7 * kHour);
        CHECK(house.room_setpoint() == 21.5F);
        house.restart(2 * kHour);
        house.run(kMinute);
        CHECK(house.room_setpoint() == (fixed ? 18.0F : 21.5F));
    }
}

TEST_CASE("B30: a setpoint that the user chose in the same slot survives a restart") {
    House house({}, kBefore6, kWeek);
    run_to(house, 9 * kHour);
    house.set_room(20.0F);
    for (int i = 0; i < 3; ++i) {
        house.restart(10 * kMinute);
        house.run(kHour);
        CHECK(house.room_setpoint() == 20.0F);
    }
    run_to(house, (17 * kHour) + kMinute);
    CHECK(house.room_setpoint() == 22.0F);
}

TEST_CASE("B30: a restart in a hold does not bring a point that passed during the hold") {
    House house({}, kBefore6, kWeek);
    run_to(house, 7 * kHour);
    CHECK(house.request(R"({"mode":"away"})") == Refusal::None);
    run_to(house, 9 * kHour);
    house.restart(kMinute);
    house.run(kHour);
    CHECK(house.request(R"({"mode":"boost"})") == Refusal::None);
    CHECK(house.room_setpoint() == 23.5F);  // as in the original, 2 K above the setpoint from before the hold
}

TEST_CASE("B30: it waits for the clock, and applies the point once") {
    House house({}, kBefore6, kWeek);
    run_to(house, 7 * kHour);
    house.clock_is_set = false;
    house.restart(2 * kHour);
    house.run(kHour);
    CHECK(house.room_setpoint() == 21.5F);
    house.clock_is_set = true;
    house.run(kMinute);
    CHECK(house.room_setpoint() == 18.0F);
    house.set_room(19.0F);
    house.run(kHour);
    CHECK(house.room_setpoint() == 19.0F);
}

TEST_CASE("B30: a new schedule text applies the point in force only if that is another one") {
    House house({}, kBefore6, kWeek);
    run_to(house, 9 * kHour);
    house.set_room(20.0F);
    REQUIRE(house.settings.set(Id::Schedule, R"({"mo":[{"t":"08:00","v":18}],"tu":[{"t":"08:00","v":17}]})"));
    house.run(kMinute);
    CHECK(house.room_setpoint() == 20.0F);  // only Tuesday is new
    REQUIRE(house.settings.set(Id::Schedule, R"({"mo":[{"t":"08:00","v":19}]})"));
    house.run(kMinute);
    CHECK(house.room_setpoint() == 19.0F);
    REQUIRE(house.settings.set(Id::Schedule, "{}"));
    house.run(kMinute);
    CHECK(house.room_setpoint() == 19.0F);
}

TEST_CASE("B30: a point missed during a hold becomes the setpoint for the end of the hold") {
    House house({}, kBefore6, kWeek);
    run_to(house, 9 * kHour);
    CHECK(house.request(R"({"mode":"away","minutes":120})") == Refusal::None);
    REQUIRE(house.settings.set(Id::Schedule, R"({"mo":[{"t":"08:30","v":19}]})"));
    house.run(kHour);
    CHECK(house.room_setpoint() == 16.0F);
    CHECK(house.hold().mode() == HoldMode::Away);
    house.run(kHour + kMinute);
    CHECK(house.room_setpoint() == 19.0F);
}

TEST_CASE("B30: points that pass during a hold or in the mode cool count as done, also after a restart") {
    for (const bool cool : {true, false}) {
        CAPTURE(cool);
        House house({}, kBefore6, kWeek);
        run_to(house, 7 * kHour);
        if (cool) {
            REQUIRE(house.settings.set(Id::ChMode, "cool"));
        } else {
            CHECK(house.request(R"({"mode":"away"})") == Refusal::None);
        }
        run_to(house, 9 * kHour);
        CHECK(house.room_setpoint() == (cool ? 21.5F : 16.0F));
        REQUIRE(house.settings.set(Id::ChMode, "heat"));
        house.set_room(20.0F);  // this ends the hold
        house.run(kMinute);
        CHECK(house.hold().mode() == HoldMode::Off);
        house.restart(kMinute);
        house.run(kHour);
        CHECK(house.room_setpoint() == 20.0F);
    }
}

TEST_CASE("B30: in the mode cool nothing is applied after a start") {
    House house({}, kBefore6, kWeek);
    run_to(house, 7 * kHour);
    REQUIRE(house.settings.set(Id::ChMode, "cool"));
    house.restart(2 * kHour);
    house.run(kHour);
    CHECK(house.room_setpoint() == 21.5F);
}

TEST_CASE("B30: with a schedule that is off nothing waits") {
    House house(all_but(&ScheduleDeviations::switching_on_applies), kBefore6, kWeek);
    run_to(house, 7 * kHour);
    house.settings.set<Id::ScheduleEn>(false);
    house.restart(2 * kHour);
    house.run(kMinute);
    house.settings.set<Id::ScheduleEn>(true);
    house.run(kMinute);
    CHECK(house.room_setpoint() == 21.5F);
}

TEST_CASE("B31: a change by the user just after a point stays") {
    for (const bool fixed : {true, false}) {
        CAPTURE(fixed);
        House house(fixed ? ScheduleDeviations{} : all_but(&ScheduleDeviations::point_applied_once), kBefore6, kWeek);
        run_to(house, (8 * kHour) + 25);
        CHECK(house.room_setpoint() == 18.0F);
        house.set_room(20.0F);
        house.run(kHour);
        CHECK(house.room_setpoint() == (fixed ? 20.0F : 18.0F));
    }
}

TEST_CASE("B31: a hold that the user ends in the minute of a point is not followed by that point") {
    House house({}, kBefore6, kWeek);
    run_to(house, 7 * kHour);
    CHECK(house.request(R"({"mode":"away"})") == Refusal::None);
    run_to(house, (8 * kHour) + 5);
    house.set_room(20.0F);
    house.run(kHour);
    CHECK(house.room_setpoint() == 20.0F);
}

TEST_CASE("B31: a clock that is set back does not bring a point again, a wrong one does not stop the schedule") {
    House house({}, kBefore6, kWeek);
    run_to(house, (8 * kHour) + (5 * kMinute));
    house.set_room(20.0F);
    house.clock_ahead_s = -kHour;  // 07:05
    REQUIRE(house.settings.set(Id::ChMode, "cool"));
    house.run(kMinute);
    REQUIRE(house.settings.set(Id::ChMode, "heat"));  // the schedule searches again
    house.restart(0);
    house.run(2 * kHour);
    CHECK(house.room_setpoint() == 20.0F);

    House wrong({}, kBefore6 + (70 * kDay), kWeek);
    wrong.run(kHour);
    CHECK(wrong.room_setpoint() == 21.5F);
    wrong.clock_ahead_s = -70 * kDay;
    wrong.restart(0);
    wrong.run(2 * kHour);
    CHECK(wrong.room_setpoint() == 18.0F);
}

TEST_CASE("B31: a clock that is set back over two points brings neither of them again") {
    House house({}, kBefore6, kWeek);
    run_to(house, (8 * kHour) + 5);  // the next point has not been looked up yet
    CHECK(house.room_setpoint() == 18.0F);
    house.clock_ahead_s = -((2 * kHour) + (10 * kMinute));  // 05:50
    house.run(20 * kMinute);
    CHECK(house.room_setpoint() == 18.0F);
    house.set_room(20.0F);
    house.run(2 * kHour);  // 08:10
    CHECK(house.room_setpoint() == 20.0F);
    house.run(9 * kHour);  // 17:10
    CHECK(house.room_setpoint() == 22.0F);
}

TEST_CASE("B31: a clock set back over two points brings none again, also when the schedule is looked up again") {
    for (const bool restarts : {true, false}) {
        CAPTURE(restarts);
        House house({}, kBefore6, kWeek);
        run_to(house, (8 * kHour) + (5 * kMinute));
        CHECK(house.room_setpoint() == 18.0F);
        house.clock_ahead_s = -((2 * kHour) + (15 * kMinute));  // 05:50
        if (restarts) {
            house.restart(0);
        } else {
            REQUIRE(house.settings.set(Id::ChMode, "cool"));
            house.run(kMinute);
            REQUIRE(house.settings.set(Id::ChMode, "heat"));
        }
        house.run(20 * kMinute);
        CHECK(house.room_setpoint() == 18.0F);
        house.set_room(20.0F);
        house.run(2 * kHour);
        CHECK(house.room_setpoint() == 20.0F);
        house.run(9 * kHour);
        CHECK(house.room_setpoint() == 22.0F);
    }
}

TEST_CASE("B32: switching the schedule on applies the point in force and drops the old one") {
    for (const bool fixed : {true, false}) {
        CAPTURE(fixed);
        const ScheduleDeviations fixes =
            fixed ? ScheduleDeviations{} : all_but(&ScheduleDeviations::switching_on_applies);
        House house(fixes, kBefore6, kWeek);
        run_to(house, 9 * kHour);
        house.settings.set<Id::ScheduleEn>(false);
        house.set_room(20.0F);
        house.run(kHour);
        CHECK(house.room_setpoint() == 20.0F);
        house.settings.set<Id::ScheduleEn>(true);
        house.run(kMinute);
        CHECK(house.room_setpoint() == (fixed ? 18.0F : 20.0F));
    }
}

TEST_CASE("B32: the point that was waited for when the schedule was switched off does not come") {
    for (const bool fixed : {true, false}) {
        CAPTURE(fixed);
        const ScheduleDeviations fixes =
            fixed ? ScheduleDeviations{} : all_but(&ScheduleDeviations::switching_on_applies);
        House house(fixes, kBefore6, kWeek);
        house.run(5 * kMinute);
        house.settings.set<Id::ScheduleEn>(false);
        run_to(house, 9 * kHour);
        house.settings.set<Id::ScheduleEn>(true);
        house.run(kMinute);
        CHECK(house.room_setpoint() == (fixed ? 18.0F : 21.5F));
    }
}

TEST_CASE("B32: during a hold it changes the setpoint for the end only, and \"on\" while it is on changes nothing") {
    House house({}, kBefore6, kWeek);
    run_to(house, 9 * kHour);
    house.set_room(20.0F);
    house.settings.set<Id::ScheduleEn>(true);
    house.run(kMinute);
    CHECK(house.room_setpoint() == 20.0F);
    house.settings.set<Id::ScheduleEn>(false);
    house.run(kMinute);
    CHECK(house.request(R"({"mode":"boost","minutes":10})") == Refusal::None);
    house.settings.set<Id::ScheduleEn>(true);
    house.run(5 * kMinute);
    CHECK(house.room_setpoint() == 22.0F);
    house.run(6 * kMinute);
    CHECK(house.room_setpoint() == 18.0F);
}

TEST_CASE("a point just after the end of a hold is applied") {
    for (std::int64_t second = 0; second < 40; second += 5) {
        CAPTURE(second);
        House house({}, kBefore6, kWeek);
        run_to(house, 7 * kHour);
        CHECK(house.request(R"({"mode":"away"})") == Refusal::None);
        run_to(house, (8 * kHour) - second);
        CHECK(house.request(R"({"mode":"off"})") == Refusal::None);
        CHECK(house.room_setpoint() == (second == 0 ? 18.0F : 21.5F));
        house.run(2 * kMinute);
        CHECK(house.room_setpoint() == 18.0F);
    }
}

TEST_CASE("clock set back during a hold: a point that was applied does not come again") {
    House house({}, kBefore6, kWeek);
    run_to(house, (8 * kHour) + (30 * kMinute));
    REQUIRE(house.room_setpoint() == 18.0F);
    CHECK(house.request(R"({"mode":"away"})") == Refusal::None);
    house.run(kMinute);
    house.clock_ahead_s = -90 * kMinute;
    house.run(kMinute);
    house.set_room(21.0F);  // this ends the hold, at 07:02 by the clock
    house.run(2 * kHour);
    CHECK(house.room_setpoint() == 21.0F);
}

TEST_CASE("B35: a new time zone moves the waiting point and applies the one in force") {
    for (const bool fixed : {true, false}) {
        CAPTURE(fixed);
        const ScheduleDeviations fixes =
            fixed ? ScheduleDeviations{} : all_but(&ScheduleDeviations::time_zone_acts_at_once);
        House house(fixes, kBefore6, kWeek);
        run_to(house, (6 * kHour) + (30 * kMinute));
        REQUIRE(house.settings.set(Id::Tz, "EET-2"));  // now it is 08:30
        house.run(kMinute);
        CHECK(house.room_setpoint() == (fixed ? 18.0F : 21.5F));
        run_to(house, (15 * kHour) + kMinute);  // 17:01
        CHECK(house.room_setpoint() == 22.0F);

        House west(fixes, kBefore6, kWeek);
        run_to(west, (6 * kHour) + (30 * kMinute));
        REQUIRE(west.settings.set(Id::Tz, "XXX1"));  // now it is 05:30
        west.run(kMinute);
        CHECK(west.room_setpoint() == (fixed ? 16.0F : 21.5F));
        run_to(west, (8 * kHour) + kMinute);  // 07:01
        CHECK(west.room_setpoint() == (fixed ? 21.5F : 18.0F));
    }
}

TEST_CASE("B36: the order of the entries in the text does not matter") {
    constexpr const char* kMixed =
        R"({"mo":[{"t":"22:30","v":16},{"t":"08:00","v":18},{"t":"17:00","v":22},{"t":"06:00","v":21.5}]})";
    for (const bool fixed : {true, false}) {
        CAPTURE(fixed);
        const ScheduleDeviations fixes =
            fixed ? ScheduleDeviations{} : all_but(&ScheduleDeviations::entries_in_any_order);
        House house(fixes, kBefore6, "{}");
        house.run(kMinute);
        REQUIRE(house.settings.set(Id::Schedule, kMixed));
        house.run(kMinute);
        CHECK(house.room_setpoint() == (fixed ? 16.0F : 21.5F));  // of a week ago: the latest, or the last in the text
        run_to(house, (6 * kHour) + kMinute);
        CHECK(house.room_setpoint() == 21.5F);
        run_to(house, (8 * kHour) + kMinute);
        CHECK(house.room_setpoint() == (fixed ? 18.0F : 21.5F));
        run_to(house, (17 * kHour) + kMinute);
        CHECK(house.room_setpoint() == (fixed ? 22.0F : 21.5F));
        run_to(house, 23 * kHour);
        CHECK(house.room_setpoint() == 16.0F);
        CHECK(house.settings.get<Id::Schedule>() == kMixed);
    }
}

TEST_CASE("two entries at the same time: the first one is applied, the last one is in force") {
    House house({}, kBefore6, R"({"mo":[{"t":"06:00","v":19},{"t":"06:00","v":20}]})");
    house.run(20 * kMinute);
    CHECK(house.room_setpoint() == 19.0F);
}

}  // namespace
