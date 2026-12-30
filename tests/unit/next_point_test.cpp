#include <doctest/doctest.h>

#include <cstdint>
#include <utility>

#include "ot3/schedule_deviations.h"
#include "schedule_house.h"
#include "settings_original.h"

/// RoomSchedule::next_point(): what the page shows.
namespace {

using namespace ot3::test;
using ot3::schedule::NextPoint;
using ot3::schedule::ScheduleDeviations;
using ot3::settings::Id;
using ot3::settings::Refusal;

constexpr const char* kMondays = R"({"mo":[{"t":"06:00","v":21},{"t":"08:00","v":18},{"t":"22:30","v":16}]})";
constexpr std::int64_t kSix = kMonday + (6 * kHour);
constexpr std::int64_t kEight = kMonday + (8 * kHour);
constexpr std::int64_t kHalfPastTen = kMonday + (22 * kHour) + (30 * kMinute);

NextPoint known(std::int64_t unix_s, float value_c) {
    return {.state = NextPoint::State::Known, .point = {.unix_s = unix_s, .value_c = value_c}};
}

/// Runs to that time and returns the next point.
NextPoint next_at(House& house, std::int64_t unix_s) {
    house.run_until(unix_s);
    return house.next_point();
}

TEST_CASE("the next point: in every pass the one that comes, also right after a start, a point and a new text") {
    House house({}, kSix - kHour, kMondays);
    CHECK(house.next_point() == known(kSix, 21.0F));  // before the first pass
    while (house.clock_s <= kSix) {
        REQUIRE(house.next_point().state == NextPoint::State::Known);
        house.run(house.pass_every_s);
    }
    while (house.clock_s <= kEight) {
        REQUIRE(house.next_point() == known(kEight, 18.0F));
        house.run(house.pass_every_s);
    }
    CHECK(house.next_point() == known(kHalfPastTen, 16.0F));
    REQUIRE(house.settings.set(Id::Schedule, R"({"mo":[{"t":"06:00","v":21},{"t":"09:00","v":19}]})"));
    house.run(house.pass_every_s);
    CHECK(house.next_point() == known(kEight + kHour, 19.0F));
    CHECK(next_at(house, kEight + (2 * kHour)) == known(kSix + (7 * kDay), 21.0F));
}

TEST_CASE("the next point: unknown without schedule or clock and in the mode cool, which is not the same as none") {
    House house({}, kSix - kHour, kMondays);
    house.run(kMinute);
    REQUIRE(house.next_point().state == NextPoint::State::Known);
    NextPoint::State expected = NextPoint::State::Unknown;
    SUBCASE("switched off") {
        house.settings.set<Id::ScheduleEn>(false);
    }
    SUBCASE("clock not set") {
        house.clock_is_set = false;
        house.restart(kMinute);
    }
    SUBCASE("no point") {
        REQUIRE(house.settings.set(Id::Schedule, R"({"mo":[{"t":"06:00"}]})"));
        expected = NextPoint::State::None;
    }
    SUBCASE("cool") {
        REQUIRE(house.settings.set(Id::ChMode, "cool"));
    }
    house.run(kMinute);
    CHECK(house.next_point().state == expected);
}

TEST_CASE("the next point: an early start does not change it") {
    House house({}, kSix - (2 * kHour), kMondays);
    house.settings.set<Id::OptStart>(true);
    house.set_room(18.0F);
    house.room_c = 19.5F;  // at 30 minutes per kelvin the early start is at 05:15
    CHECK(next_at(house, kSix - (50 * kMinute)) == known(kSix, 21.0F));
    CHECK(house.room_setpoint() == 18.0F);
    CHECK(next_at(house, kSix - (30 * kMinute)) == known(kSix, 21.0F));
    CHECK(house.room_setpoint() == 21.0F);
    CHECK(next_at(house, kSix + kMinute) == known(kEight, 18.0F));
}

TEST_CASE("the next point: during a hold those ahead of the clock") {
    House house({}, kSix - kHour, kMondays);
    REQUIRE(house.request(R"({"mode":"away","temp":15})") == Refusal::None);
    CHECK(next_at(house, kSix - kMinute) == known(kSix, 21.0F));
    CHECK(next_at(house, kSix + kMinute) == known(kEight, 18.0F));
    CHECK(house.room_setpoint() == 15.0F);
}

TEST_CASE("the next point: a hold that ends before it, and one that ends after it") {
    for (const auto& [request, ends_before] : {std::pair{R"({"mode":"boost","temp":23,"minutes":30})", true},
                                               {R"({"mode":"boost","temp":23,"minutes":90})", false}}) {
        CAPTURE(request);
        House house({}, kSix - kHour, kMondays);
        REQUIRE(house.request(request) == Refusal::None);
        CHECK(next_at(house, kSix - (31 * kMinute)) == known(kSix, 21.0F));  // both hold
        CHECK(house.room_setpoint() == 23.0F);
        CHECK(next_at(house, kSix - (29 * kMinute)) == known(kSix, 21.0F));
        CHECK((house.room_setpoint() == 23.0F) == !ends_before);
        CHECK(next_at(house, kSix + kMinute) == known(kEight, 18.0F));
        CHECK(house.room_setpoint() == (ends_before ? 21.0F : 23.0F));
        CHECK(next_at(house, kSix + (31 * kMinute)) == known(kEight, 18.0F));
        CHECK(house.room_setpoint() == 21.0F);  // the point counts from its time on, also under the hold
    }
}

TEST_CASE("the next point: its setpoint within the limits, as it will be applied") {
    for (const bool fixed : {true, false}) {
        CAPTURE(fixed);
        House house(fixed ? ScheduleDeviations{} : all_but(&ScheduleDeviations::setpoint_within_limits), kSix - kHour,
                    kMondays);
        house.settings.set<Id::RoomSpMax>(20);
        CHECK(next_at(house, kSix - kMinute) == known(kSix, fixed ? 20.0F : 21.0F));
        house.run(2 * kMinute);
        CHECK(house.room_setpoint() == (fixed ? 20.0F : 21.0F));
    }
}

TEST_CASE("the next point: one that lies behind a clock that was set ahead is not shown, also before the next pass") {
    House house({}, kSix - kHour, kMondays);
    house.run(kMinute);
    REQUIRE(house.next_point() == known(kSix, 21.0F));
    house.clock_ahead_s = 2 * kHour;
    CHECK(house.next_point() == known(kEight, 18.0F));
}

TEST_CASE("the next point: one that was applied does not come again when the clock is set back") {
    House house({}, kSix - kHour, kMondays);
    house.run_until(kSix + kMinute);
    house.clock_ahead_s = -5 * kMinute;
    CHECK(house.next_point() == known(kEight, 18.0F));
    house.run(kMinute);
    CHECK(house.next_point() == known(kEight, 18.0F));
}

}  // namespace
