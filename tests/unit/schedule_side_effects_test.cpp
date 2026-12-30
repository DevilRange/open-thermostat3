#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <random>
#include <string>
#include <vector>

#include "ot3/schedule_deviations.h"
#include "schedule_house.h"
#include "settings_original.h"

/// Decision 0006: a correction acts in the faulty case and nowhere else. Two houses live through the same days, one as
/// the original and one with corrections. None of the faults can occur in these days, so both must do the same.
namespace {

using namespace ot3::test;
using ot3::schedule::ScheduleDeviations;
using ot3::settings::Id;

using Switches = std::array<bool, sizeof(ScheduleDeviations)>;

/// Points at full hours in the order of time, not above the room limits.
constexpr const char* kDays =
    R"({"mo":[{"t":"00:00","v":17},{"t":"06:00","v":21.5},{"t":"08:00","v":18},{"t":"17:00","v":22},{"t":"23:00","v":16}],
        "tu":[{"t":"06:00","v":21},{"t":"22:00","v":16.5}],"we":[],"fr":[{"t":"07:00","v":20.5}],
        "sa":[{"t":"08:00","v":22},{"t":"09:00","v":21}],"su":[{"t":"02:00","v":15},{"t":"08:00","v":21.5}]})";

enum class Event : std::uint8_t { Setpoint, Boost, Away, HoldOff, ModeOff, ModeHeat, Restart, Nothing };

struct Step {
    Event event = Event::Nothing;
    float value_c = 0.0F;
};

/// What happens in the middle of each half hour. A setpoint is changed only when no early start can run, because there
/// B33 acts: from 3 hours before a warmer point.
std::vector<Step> random_days(std::uint32_t seed, std::size_t days) {
    constexpr std::size_t kHalfHours = 48;
    constexpr std::uint32_t kKinds = 16;  // in most half hours nothing happens
    std::mt19937 random(seed);
    std::vector<Step> steps;
    while (steps.size() < days * kHalfHours) {
        const auto kind = static_cast<std::uint32_t>(random() % kKinds);
        const std::size_t hour = steps.size() % kHalfHours / 2;
        const bool quiet = (hour >= 8 && hour < 12) || hour >= 19;
        const auto event = static_cast<Event>(std::min(kind, static_cast<std::uint32_t>(Event::Nothing)));
        steps.push_back({.event = event == Event::Setpoint && !quiet ? Event::Nothing : event,
                         .value_c = 15.0F + (static_cast<float>(random() % 20) * 0.5F)});
    }
    return steps;
}

void act(House& house, const Step& step) {
    using ot3::settings::Refusal;
    switch (step.event) {
        case Event::Setpoint:
            house.set_room(step.value_c);
            break;
        case Event::Boost:
            CHECK(house.request(R"({"mode":"boost","minutes":150})") == Refusal::None);
            break;
        case Event::Away:
            CHECK(house.request(R"({"mode":"away"})") == Refusal::None);
            break;
        case Event::HoldOff:
            CHECK(house.request(R"({"mode":"off"})") == Refusal::None);
            break;
        case Event::ModeOff:
            REQUIRE(house.settings.set(Id::ChMode, "off"));
            break;
        case Event::ModeHeat:
            REQUIRE(house.settings.set(Id::ChMode, "heat"));
            break;
        case Event::Restart:
            house.restart(kMinute);
            break;
        case Event::Nothing:
            break;
    }
}

struct Run {
    std::int64_t start_s;
    const char* zone;
    std::vector<Step> steps;
};

/// The setpoint and the hold every quarter of an hour, and the learned rate.
std::vector<float> live(const Run& run, const ScheduleDeviations& fixes) {
    constexpr std::int64_t kQuarter = 15 * kMinute;
    House house(fixes, run.start_s, kDays);
    house.pass_every_s = 20;  // as often as the schedule checks: these are many days
    REQUIRE(house.settings.set(Id::Tz, run.zone));
    house.run(5 * kMinute);  // on a restart with nothing remembered B30 acts, as it should: that is over now
    house.set_room(19.0F);
    house.settings.set<Id::OptStart>(true);
    std::vector<float> result;
    for (const Step& step : run.steps) {
        house.run(kQuarter);
        result.push_back(house.room_setpoint());
        act(house, step);
        house.room_c += (house.room_setpoint() - house.room_c) * 0.2F;  // the room follows slowly
        house.run(step.event == Event::Restart ? kQuarter - kMinute : kQuarter);
        result.push_back(house.room_setpoint());
        result.push_back(static_cast<float>(house.hold().mode()));
        result.push_back(house.minutes_per_k());
    }
    return result;
}

constexpr std::size_t kRuns = 3;

/// Every correction alone and all together; the pairs are shared among the runs, because one run takes long.
std::vector<Switches> combinations(std::size_t run) {
    std::vector<Switches> result;
    for (std::size_t first = 0; first < Switches{}.size(); ++first) {
        for (std::size_t second = first; second < Switches{}.size(); ++second) {
            Switches switches{};
            switches[first] = true;
            switches[second] = true;
            if (first == second || (first + second) % kRuns == run) {
                result.push_back(switches);
            }
        }
    }
    Switches all{};
    all.fill(true);
    result.push_back(all);
    return result;
}

TEST_CASE("without a fault the corrections change nothing: midnight, new week, summer time") {
    constexpr std::size_t kDaysEach = 5;
    constexpr const char* kBerlin = "CET-1CEST,M3.5.0,M10.5.0/3";
    const std::array<Run, kRuns> runs = {
        Run{kMonday - (3 * kDay), "UTC0", random_days(1, kDaysEach)},
        Run{1774742400 - (3 * kDay), kBerlin, random_days(2, kDaysEach)},   // 2026-03-29, summer time begins
        Run{1792886400 - (3 * kDay), kBerlin, random_days(3, kDaysEach)}};  // 2026-10-25, it ends
    for (std::size_t number = 0; number < kRuns; ++number) {
        const Run& run = runs[number];
        CAPTURE(run.start_s);
        const std::vector<float> original = live(run, kScheduleAsTheOriginal);
        for (const Switches& switches : combinations(number)) {
            std::string on;
            for (const bool one : switches) {
                on += one ? '1' : '0';
            }
            CAPTURE(on);
            CHECK(live(run, std::bit_cast<ScheduleDeviations>(switches)) == original);
        }
    }
}

}  // namespace
