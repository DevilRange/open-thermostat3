// The tasks of the device read the clock at different moments. A value can be newer than the pass that uses it.
#include "moments.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdlib>
#include <string>

#include "controllers.h"
#include "simulation.h"

namespace ot3::sim {
namespace {

constexpr std::int64_t kStart = 1799918400;  // 14 January 2027, 10:20 local time

Scenario sent_values(Algorithm algorithm, std::uint32_t counter_start_ms) {
    Scenario scenario;
    scenario.start_unix_s = kStart;
    scenario.duration_ms = 2 * kHourMs;
    scenario.counter_start_ms = counter_start_ms;
    return scenario.at(0, Knob::Algorithm, static_cast<double>(algorithm))
        .at(0, Knob::RoomSource, static_cast<double>(RoomSource::Pushed))
        .at(0, Knob::OutsideSource, static_cast<double>(OutsideSource::Pushed))
        .at(0, Knob::RoomStartC, 17)
        .at(0, Knob::OutsideMeanC, 0);
}

TEST_CASE("the moments are the same for the same seed, and stay near the step") {
    constexpr std::int64_t kStepMs = 250;
    MomentSource one{7};
    MomentSource two{7};
    MomentSource other{8};
    int earlier = 0;
    int later = 0;
    int equal = 0;
    int boiler_first = 0;
    int different = 0;
    std::int32_t slowest_ms = 0;
    constexpr int kSteps = 100'000;  // almost 7 hours
    std::int64_t boiler_ms = -kStepMs;
    for (int i = 0; i < kSteps; ++i) {
        const std::int64_t now_ms = i * kStepMs;
        const Moments moments = one.next(now_ms, kStepMs, now_ms);
        const Moments same = two.next(now_ms, kStepMs, now_ms);
        REQUIRE(moments.pushed_room_ms == same.pushed_room_ms);
        REQUIRE(moments.boiler_task_ms == same.boiler_task_ms);
        REQUIRE(moments.pass_ms == same.pass_ms);
        REQUIRE(std::abs(moments.pushed_room_ms) < kStepMs);
        REQUIRE(std::abs(moments.pushed_outside_ms) < kStepMs);
        REQUIRE(std::abs(moments.weather_ms) < kStepMs);
        REQUIRE(now_ms + moments.boiler_task_ms > boiler_ms);  // its clock never goes back
        boiler_ms = now_ms + moments.boiler_task_ms;
        earlier += moments.pushed_room_ms < 0 ? 1 : 0;
        later += moments.pushed_room_ms > 0 ? 1 : 0;
        equal += moments.pushed_room_ms == 0 ? 1 : 0;
        boiler_first += moments.boiler_task_first ? 1 : 0;
        different += moments.pushed_room_ms != other.next(now_ms, kStepMs, now_ms).pushed_room_ms ? 1 : 0;
        slowest_ms = std::min(slowest_ms, moments.pass_ms);
    }
    constexpr int kFifth = kSteps / 5;
    CHECK(std::min(earlier, later) > kFifth);
    CHECK(equal > kFifth / 2);
    CHECK(std::min(boiler_first, kSteps - boiler_first) > kFifth);
    CHECK(different > kSteps / 2);
    CHECK(slowest_ms <= -2000);
    CHECK(slowest_ms >= -2500 - kStepMs);
}

/// A value that is newer than the pass counted as 49.7 days old: the heating went off until the next one.
TEST_CASE("a fresh value counts, also if it came after the begin of the pass") {
    for (const Algorithm algorithm : kAlgorithms) {
        for (const std::uint32_t counter_start_ms : {0U, 0U - static_cast<std::uint32_t>(kHourMs)}) {
            CAPTURE(static_cast<int>(algorithm));
            CAPTURE(counter_start_ms);
            const RunResult result = run(sent_values(algorithm, counter_start_ms), *controller_by_name("core"));
            CHECK_MESSAGE(result.violations.empty(), text_of(result.violations));
        }
    }
}

}  // namespace
}  // namespace ot3::sim
