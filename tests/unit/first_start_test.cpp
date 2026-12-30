#include <doctest/doctest.h>

#include <algorithm>
#include <string>

#include "ot3/our_entries.h"
#include "ot3/schedule_deviations.h"
#include "schedule_house.h"
#include "settings_original.h"

/// A start for which no last point is stored (docs/design-decisions.md, 66): the very first one of ours, the first one
/// after the original has run, and every one without a storage of our own. The setpoint in use stays.
namespace {

using namespace ot3::test;
using ot3::schedule::HoldMode;
using ot3::schedule::ScheduleDeviations;
using ot3::settings::Id;
using ot3::settings::Refusal;

constexpr const char* kWeek =
    R"({"mo":[{"t":"06:00","v":21.5},{"t":"08:00","v":18},{"t":"17:00","v":22},{"t":"22:30","v":16}]})";
constexpr std::int64_t kBefore6 = kMonday + (5 * kHour) + (50 * kMinute);
constexpr std::int64_t kNine = kMonday + (9 * kHour);

/// As it stands in the storage, not as a change.
void load_setpoint(House& house, float value_c) {
    REQUIRE(house.settings.load(Id::RoomSp, value_c));
}

/// Ours for the first time, with the settings of the original: the schedule is on, 20 degrees set by hand.
struct MovedIn : House {
    MovedIn() : House({}, kNine, kWeek) {
        load_setpoint(*this, 20.0F);
        restart(0);
    }
};

TEST_CASE("the first start: a setpoint set by hand stays, the next point is applied, a missed one is made up for") {
    MovedIn house;
    house.run(kHour);
    CHECK(house.room_setpoint() == 20.0F);
    CHECK_FALSE(house.settings.unsaved()[ot3::settings::index_of(Id::RoomSp)]);
    CHECK(std::ranges::count(house.storage.settings.written, "roomSp") == 0);
    house.run_until(kMonday + (17 * kHour) + kMinute);
    CHECK(house.room_setpoint() == 22.0F);
    house.restart(6 * kHour);
    house.run(kMinute);
    CHECK(house.room_setpoint() == 16.0F);
}

TEST_CASE("the first start: a restart directly after it does not bring the point either") {
    MovedIn house;
    house.run(kMinute);
    house.restart(kMinute);
    house.run(kHour);
    CHECK(house.room_setpoint() == 20.0F);
}

TEST_CASE("the first start without a clock: the same once it is set, but a new text meanwhile is applied") {
    for (const bool new_text : {false, true}) {
        CAPTURE(new_text);
        MovedIn house;
        house.clock_is_set = false;
        house.restart(0);
        house.run(kMinute);
        if (new_text) {
            REQUIRE(house.settings.set(Id::Schedule, R"({"mo":[{"t":"08:30","v":19}]})"));
        }
        house.run(kMinute);
        house.clock_is_set = true;
        house.run(kMinute);
        CHECK(house.room_setpoint() == (new_text ? 19.0F : 20.0F));
    }
}

TEST_CASE("the first text with the schedule on, and switching it on later, apply the point in force") {
    House first({}, kNine, "");
    load_setpoint(first, 20.0F);
    first.restart(0);
    first.run(kMinute);
    REQUIRE(first.settings.set(Id::Schedule, kWeek));
    first.run(kMinute);
    CHECK(first.room_setpoint() == 18.0F);

    MovedIn later;
    later.settings.set<Id::ScheduleEn>(false);
    later.restart(0);
    later.run(kHour);
    CHECK(later.room_setpoint() == 20.0F);
    later.settings.set<Id::ScheduleEn>(true);
    later.run(kMinute);
    CHECK(later.room_setpoint() == 18.0F);
}

TEST_CASE("a hold of the original goes on; at its end counts its setpoint or a point from after its start") {
    struct Case {
        std::int64_t begins_s;
        float after_c;
    };
    for (const Case& now : {Case{7 * kHour, 18.0F}, Case{(8 * kHour) + (30 * kMinute), 20.0F}}) {
        CAPTURE(now.begins_s);
        House original(kScheduleAsTheOriginal, kBefore6, kWeek);
        original.run_until(kMonday + now.begins_s);
        original.set_room(20.0F);
        CHECK(original.request(R"({"mode":"away","minutes":240})") == Refusal::None);
        original.run_until(kNine);

        House ours({}, kNine, kWeek);
        ours.storage.entries = original.storage.entries;
        load_setpoint(ours, original.room_setpoint());
        ours.restart(kMinute);
        ours.run(kHour);
        CHECK(ours.hold().mode() == HoldMode::Away);
        CHECK(ours.room_setpoint() == 16.0F);
        ours.run_until(kMonday + (13 * kHour));
        CHECK(ours.hold().mode() == HoldMode::Off);
        CHECK(ours.room_setpoint() == now.after_c);
    }
}

TEST_CASE(
    "back from the original: what was remembered weeks ago is forgotten; if nobody notices, the point is applied") {
    for (const bool noticed : {true, false}) {
        CAPTURE(noticed);
        House house({}, kBefore6, kWeek);
        house.run_until(kNine);
        house.clock_s += 21 * kDay;
        load_setpoint(house, 20.0F);  // set by hand with the original
        if (noticed) {
            ot3::forget_schedule_and_hold(house.storage.ours);
            CHECK(house.storage.ours.entries.empty());
        }
        house.restart(0);
        house.run(kMinute);
        CHECK(house.room_setpoint() == (noticed ? 20.0F : 18.0F));
    }
}

TEST_CASE("without a storage of our own a setpoint set by hand outlives every restart") {
    House house({}, kBefore6, kWeek);
    house.storage.ours.broken_keys = {"pointAt", "pointValue"};
    house.run_until(kNine);
    CHECK(house.room_setpoint() == 18.0F);
    house.set_room(20.0F);
    for (int i = 0; i < 2; ++i) {
        house.restart(kMinute);
        house.run(kMinute);
        CHECK(house.room_setpoint() == 20.0F);
    }
}

}  // namespace
