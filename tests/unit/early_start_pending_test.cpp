#include <doctest/doctest.h>

#include <cstdint>
#include <string_view>

#include "ot3/schedule_deviations.h"
#include "schedule_house.h"

/// Burner protection steps aside while "the early start of the schedule is warming up", as long as that is pending
/// (F05, "It steps aside"). Its table has no line for a hold, a boost or an absence, so in those it does not step
/// aside.
namespace {

using namespace ot3::test;
using ot3::settings::Id;
using ot3::settings::Refusal;

constexpr const char* kWarmAt8 = R"({"mo":[{"t":"00:00","v":18},{"t":"08:00","v":21}]})";
constexpr std::int64_t kPointS = kMonday + (8 * kHour);

/// Monday 07:20: at 18.5 degrees and 30 minutes per kelvin the early start for 08:00 runs since 06:45.
struct WarmingUp : House {
    WarmingUp() : House({}, kMonday + (6 * kHour), kWarmAt8) {
        pass_every_s = 1;
        settings.set<Id::OptStart>(true);
        set_room(18.0F);
        room_c = 18.5F;
        run_until(kMonday + (6 * kHour) + (44 * kMinute));
        CHECK_FALSE(starts_early());
        run_until(kMonday + (7 * kHour) + (20 * kMinute));
        REQUIRE(room_setpoint() == 21.0F);
        REQUIRE(starts_early());
    }
    void hold(std::string_view body) { REQUIRE(request(body) == Refusal::None); }
};

TEST_CASE("F05: an early start is pending until the time of its point") {
    WarmingUp house;
    while (house.clock_s < kPointS) {
        house.run(1);
        CHECK(house.starts_early());
    }
    house.run(2);
    CHECK_FALSE(house.starts_early());
}

TEST_CASE("F05: an early start is no longer pending in the next pass after it was interrupted") {
    struct Case {
        std::string_view name;
        void (*interrupt)(WarmingUp& house);
    };
    for (const Case& now : {
             Case{"boost", [](WarmingUp& house) { house.hold(R"({"mode":"boost","minutes":60})"); }},
             Case{"away", [](WarmingUp& house) { house.hold(R"({"mode":"away"})"); }},
             Case{"vacation", [](WarmingUp& house) { house.hold(R"({"mode":"vacation","minutes":129600})"); }},
             Case{"schedule off", [](WarmingUp& house) { house.settings.set<Id::ScheduleEn>(false); }},
             Case{"early start off", [](WarmingUp& house) { house.settings.set<Id::OptStart>(false); }},
             Case{"empty schedule", [](WarmingUp& house) { REQUIRE(house.settings.set(Id::Schedule, "{}")); }},
             Case{"cooling", [](WarmingUp& house) { REQUIRE(house.settings.set(Id::ChMode, "cool")); }},
         }) {
        CAPTURE(now.name);
        WarmingUp house;
        now.interrupt(house);
        for (int pass = 1; pass <= 7200; ++pass) {  // also not later, nor after the time of the point
            CAPTURE(pass);
            house.run(1);
            REQUIRE_FALSE(house.starts_early());
        }
    }
}

TEST_CASE("F05: an early start is pending again after a hold only if the time of its point is still to come") {
    for (const bool ends_before_the_point : {true, false}) {
        CAPTURE(ends_before_the_point);
        WarmingUp house;
        house.hold(R"({"mode":"boost","minutes":120})");
        house.run_until(ends_before_the_point ? kPointS - (10 * kMinute) : kPointS + (10 * kMinute));
        CHECK_FALSE(house.starts_early());
        house.hold(R"({"mode":"off"})");
        house.run(1);
        CHECK(house.starts_early() == ends_before_the_point);
    }
}

/// The same course as in "what an early start learns" (schedule_rules_test.cpp): what is shown changes nothing of it.
TEST_CASE("F05: an early start that is no longer pending still learns as the original") {
    WarmingUp house;
    house.run_until(kPointS - (30 * kMinute));
    house.settings.set<Id::OptStart>(false);
    house.run_until(kPointS + (20 * kMinute));
    house.room_c = 21.0F;
    house.run_until(kPointS + (30 * kMinute));
    CHECK(house.minutes_per_k() == 30.0F);
    house.settings.set<Id::OptStart>(true);
    house.run(1);
    CHECK_FALSE(house.starts_early());
    house.run(kMinute);
    CHECK(house.minutes_per_k() == doctest::Approx(32.4).epsilon(0.01));
}

}  // namespace
