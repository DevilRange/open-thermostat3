#include <doctest/doctest.h>

#include <string>

#include "schedule_house.h"
#include "settings_original.h"

/// F07 (docs/features/F07-configurable-boost.md): the settings for a boost that is asked for without own values.
namespace {

using namespace ot3::test;
using ot3::schedule::HoldMode;
using ot3::settings::Id;
using ot3::settings::Refusal;

constexpr const char* kBoost = R"({"mode":"boost"})";
constexpr std::int64_t kNoon = kMonday + (12 * kHour);

/// Monday 12:00, setpoint 20, a boost is 3 K for 90 minutes. The next point comes on Tuesday.
struct Warm : House {
    explicit Warm(const char* text = R"({"tu":[{"t":"06:00","v":18}]})") : House({}, kNoon - kHour, text) {
        settings.set<Id::BoostDelta>(3.0F);
        settings.set<Id::BoostMinutes>(90);
        run_until(kNoon);
        set_room(20.0F);
    }
    void boost(const char* body = kBoost) { CHECK(request(body) == Refusal::None); }
    /// True if the boost runs until this minute after 12:00 and no longer.
    bool ends_after(std::int64_t minutes) {
        run_until(kNoon + (minutes * kMinute) - 5);
        const bool runs = hold().mode() == HoldMode::Boost;
        run(kMinute);
        return runs && hold().mode() == HoldMode::Off;
    }
};

TEST_CASE("a boost takes both values from the settings") {
    Warm house;
    house.boost();
    CHECK(house.room_setpoint() == 23.0F);
    CHECK(house.ends_after(90));
    CHECK(house.room_setpoint() == 20.0F);
}

TEST_CASE("own values of the request go before the settings") {
    Warm warmer;
    warmer.boost(R"({"mode":"boost","temp":21.5})");
    CHECK(warmer.room_setpoint() == 21.5F);
    CHECK(warmer.ends_after(90));
    Warm shorter;
    shorter.boost(R"({"mode":"boost","minutes":10})");
    CHECK(shorter.room_setpoint() == 23.0F);
    CHECK(shorter.ends_after(10));
}

TEST_CASE("the settings are for a boost only") {
    Warm house;
    CHECK(house.request(R"({"mode":"away"})") == Refusal::None);
    CHECK(house.room_setpoint() == 16.0F);
    house.run(kDay);
    CHECK(house.hold().mode() == HoldMode::Away);
}

TEST_CASE("changed settings act from the next boost on") {
    Warm house;
    house.boost();
    house.settings.set<Id::BoostDelta>(1.0F);
    house.settings.set<Id::BoostMinutes>(15);
    house.run(30 * kMinute);
    CHECK(house.room_setpoint() == 23.0F);
    CHECK(house.ends_after(90));
    house.boost();
    CHECK(house.room_setpoint() == 21.0F);
}

TEST_CASE("a boost during away counts from the setpoint before it, and no boost goes above the limit") {
    Warm house;
    CHECK(house.request(R"({"mode":"away"})") == Refusal::None);
    house.boost();
    CHECK(house.room_setpoint() == 23.0F);
    CHECK(house.request(R"({"mode":"off"})") == Refusal::None);
    house.settings.set<Id::RoomSpMax>(22);
    house.boost();
    CHECK(house.room_setpoint() == 22.0F);
    CHECK(house.ends_after(90));
    CHECK(house.room_setpoint() == 20.0F);
}

TEST_CASE("a boost with these values ends in time after a restart, without a clock and over a schedule point") {
    Warm restarted;
    restarted.boost();
    restarted.run(30 * kMinute);
    restarted.settings.set<Id::BoostMinutes>(15);
    restarted.restart(kMinute);
    CHECK(restarted.room_setpoint() == 23.0F);
    CHECK(restarted.ends_after(90));

    Warm without_clock;
    without_clock.clock_is_set = false;
    without_clock.boost();
    CHECK(without_clock.ends_after(90));
    CHECK(without_clock.room_setpoint() == 20.0F);

    Warm over_a_point(R"({"mo":[{"t":"13:00","v":18}]})");
    over_a_point.boost();
    CHECK(over_a_point.ends_after(90));
    CHECK(over_a_point.room_setpoint() == 18.0F);
}

}  // namespace
