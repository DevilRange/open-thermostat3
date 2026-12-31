// Days in which sensors are lost and come back: the house stays warm, and nothing heats without need (lost_values.h).
#include "lost_values.h"

#include <doctest/doctest.h>

#include <cstdint>

#include "ot3/settings.h"

namespace ot3::sim {
namespace {

constexpr double kCoolestC = 15.5;  // the lowest target of the schedule is 17
constexpr double kWarmestC = 23.5;  // the highest one is 21.5
constexpr std::int64_t kSensorIsBackMs = 5 * kMinuteMs;

void check_house(const LostValues& wanted) {
    LostValues nothing_lost = wanted;
    nothing_lost.loses = false;
    const LostValuesResult usual = run(nothing_lost);
    const LostValuesResult after = run(wanted);
    INFO(heading_of_lost_values(), line_of(nothing_lost, usual), line_of(wanted, after));
    CHECK(after.lowest_air_c > kCoolestC);
    CHECK(after.highest_air_c < kWarmestC);
    CHECK(after.needless_ms < usual.needless_ms + 5 * kMinuteMs);  // the PID goes on for a while in a warm room
    CHECK(after.needless_hours < usual.needless_hours + 1.0);
    CHECK(after.missing_hours < usual.missing_hours + 0.5);
    CHECK(after.takeovers >= 3);
    CHECK(after.shortest_stand_in_ms >= kSensorIsBackMs);

    LostValues before = wanted;
    before.fallback = false;
    CHECK(run(before).missing_hours > 5.0);  // so long a cold room without heating
}

TEST_CASE("lost sensors: PID with burner protection and hot water keeps the house warm") {
    check_house({.algorithm = Algorithm::Pid, .days = 4, .tap_minutes = 30.0, .burner_protection = 2});
}

TEST_CASE("lost sensors: the heating curve goes on without room and outside sensor") {
    const LostValues curve{.algorithm = Algorithm::Curve, .days = 5};
    check_house(curve);
    LostValues without_bridge = curve;
    without_bridge.bridge = false;
    CHECK(run(without_bridge).missing_hours > 5.0);
}

TEST_CASE(
    "lost sensors: by default no heat without end from a thermostat out of the reach of the heating (decision 88)") {
    const bool is_on = ot3::settings::Settings{}.get<ot3::settings::Id::SensorFallback>();
    for (const OutOfReach& house : {OutOfReach{.algorithm = Algorithm::Pid, .builtin_c = 8.0, .fallback = is_on},
                                    OutOfReach{.algorithm = Algorithm::Pid, .fallback = is_on},
                                    OutOfReach{.algorithm = Algorithm::Curve, .fallback = is_on},
                                    OutOfReach{.algorithm = Algorithm::Hybrid, .fallback = is_on}}) {
        CAPTURE(static_cast<int>(house.algorithm));
        CAPTURE(house.builtin_c);
        const LastHour usual = run(house);
        CHECK(usual.heating_hours == 0.0);
        CHECK(usual.highest_air_c < 21.5);  // the target is 21
    }
    // The same day with the fallback: why it is off until somebody chooses it.
    const LastHour chosen = run(OutOfReach{.fallback = true});
    CHECK(chosen.heating_hours > 0.9);
    CHECK(chosen.highest_air_c > 25.0);
}

}  // namespace
}  // namespace ot3::sim
