// The main loop and the OpenTherm task, each with the other one at work whenever a lock is free: nothing is left to
// chance here (B65). tests/device/threads runs both at the same time.
#include <doctest/doctest.h>

#include <cstdint>
#include <functional>

#include "boiler_part.h"
#include "cases/boiler_bench.h"
#include "ot3/control_settings.h"
#include "sim/kernel.h"

namespace {

using ot3::app::BoilerInput;
using ot3::app::BoilerState;
using ot3::device_test::BoilerBench;

constexpr std::uint32_t kPassMs = 1'000;  // the control works in every one
/// So that there are at most 46 passes: nothing answers them, and after a minute the boiler counts as lost.
constexpr int kRounds = 30;

/// Two kinds in turn. The setpoint is below the limit in both, so both of them can be seen.
BoilerInput input_of(std::uint32_t revision) {
    const bool is_even = revision % 2 == 0;
    ot3::control::ControlSettings settings;
    settings.heating.mode = ot3::control::HeatingMode::Manual;
    settings.heating.manual_setpoint_c = is_even ? 45.0F : 55.0F;
    settings.heating.ch_max_c = is_even ? 50.0F : 60.0F;
    BoilerInput input;
    input.orders = ot3::app::first_orders(settings);
    input.orders.revision = revision;
    return input;
}

bool worked_with(const BoilerState& state, std::uint32_t revision) {
    const auto& orders = input_of(revision).orders;
    return state.flow_target_c == orders.mode.manual_setpoint_c && state.flow_cap_c == orders.heating.ch_max_c;
}

void check_one_input(const BoilerState& state) {
    CAPTURE(state.flow_target_c);
    CAPTURE(state.flow_cap_c.value_or(0.0F));
    CHECK((worked_with(state, 0) || worked_with(state, 1)));
}

void one_pass(BoilerBench& bench) {
    bench.now_ms += kPassMs;
    static_cast<void>(bench.part.pass(bench.now_ms));
}

/// The boiler is known and works with the settings `revision`; then the owner asks for a boost of the hot water. The
/// OpenTherm task does not know of it before the next `tell()`.
void ask_for_boost(BoilerBench& bench, std::uint32_t revision) {
    constexpr std::uint32_t kUntilBoilerIsKnownMs = 120'000;
    constexpr std::uint8_t kRemoteSettings = 6;
    bench.values[kRemoteSettings] = 0x0101;  // the temperature of the hot water may be set
    bench.part.tell(input_of(revision));
    bench.work_until(kUntilBoilerIsKnownMs);
    REQUIRE(bench.part.boost_hot_water(bench.now_ms));
}

/// True if the boost has begun. Then the pass has to have worked with the settings `revision`.
bool check_boost(const BoilerState& state, std::uint32_t revision) {
    if (state.hot_water_boost) {
        CHECK(worked_with(state, revision));
    }
    return state.hot_water_boost;
}

/// `other` runs each time `work` has given a lock back.
void interleave(const std::function<void()>& work, const std::function<void()>& other) {
    ot3::sim::Kernel::current().after_each_give(other);
    work();
    ot3::sim::Kernel::current().after_each_give({});
}

/// The same, but `other` runs only once: after `work` has given a lock back `place` times before. False: never.
bool step_in(int place, const std::function<void()>& work, const std::function<void()>& other) {
    int step = 0;
    interleave(work, [&] {
        if (step++ == place) {
            other();
        }
    });
    return step > place;
}

constexpr int kPlaces = 12;  // more than a pass or tell() has

}  // namespace

TEST_CASE("a control pass works with one set of settings, also if they change whenever it gives a lock back (B65)") {
    for (const std::uint32_t first : {1U, 2U}) {  // so that each kind is once the one that the pass begins with
        CAPTURE(first);
        BoilerBench::run({}, [&](BoilerBench& bench) {
            std::uint32_t revision = first;
            bench.part.tell(input_of(revision));
            for (int round = 0; round < kRounds; ++round) {
                interleave([&] { one_pass(bench); }, [&] { bench.part.tell(input_of(++revision)); });
                check_one_input(bench.part.state());
            }
            CHECK(revision > first + kRounds);
        });
    }
}

TEST_CASE(
    "new settings reach the control all at once, also if a pass comes between any two steps of telling them (B65)") {
    for (const std::uint32_t first : {1U, 2U}) {
        CAPTURE(first);
        BoilerBench::run({}, [&](BoilerBench& bench) {
            bench.part.tell(input_of(first));
            one_pass(bench);
            int passes = 0;
            for (std::uint32_t revision = first + 1; passes < kRounds; ++revision) {
                interleave([&] { bench.part.tell(input_of(revision)); },
                           [&] {
                               one_pass(bench);
                               ++passes;
                               check_one_input(bench.part.state());
                           });
                one_pass(bench);
                CHECK(worked_with(bench.part.state(), revision));
            }
        });
    }
}

TEST_CASE("the same if the settings before them were never seen by a pass") {
    int places = 0;
    for (int place = 0; place < kPlaces; ++place) {
        CAPTURE(place);
        BoilerBench::run({}, [&](BoilerBench& bench) {
            bench.part.tell(input_of(1));
            one_pass(bench);
            bench.part.tell(input_of(2));
            const auto pass_and_look = [&] {
                one_pass(bench);
                check_one_input(bench.part.state());
            };
            places += step_in(place, [&] { bench.part.tell(input_of(3)); }, pass_and_look) ? 1 : 0;
            one_pass(bench);
            CHECK(worked_with(bench.part.state(), 3));
        });
    }
    CHECK(places > 0);
    CHECK(places < kPlaces);  // so none was left out
}

TEST_CASE("what is asked for together with new settings is never carried out with the ones before") {
    for (const std::uint32_t first : {1U, 2U}) {
        CAPTURE(first);
        BoilerBench::run({}, [&](BoilerBench& bench) {
            ask_for_boost(bench, first);
            int carried_out = 0;
            const auto pass_and_look = [&] {
                one_pass(bench);
                carried_out += check_boost(bench.part.state(), first + 1) ? 1 : 0;
            };
            interleave([&] { bench.part.tell(input_of(first + 1)); }, pass_and_look);
            pass_and_look();
            CHECK(carried_out > 0);
        });
    }
}

TEST_CASE("the same if both are told between any two steps of a pass") {
    int places = 0;
    for (int place = 0; place < kPlaces; ++place) {
        CAPTURE(place);
        BoilerBench::run({}, [&](BoilerBench& bench) {
            ask_for_boost(bench, 1);
            const bool are_told = step_in(place, [&] { one_pass(bench); }, [&] { bench.part.tell(input_of(2)); });
            static_cast<void>(check_boost(bench.part.state(), 2));
            if (are_told) {
                ++places;
                one_pass(bench);
                CHECK(check_boost(bench.part.state(), 2));
            }
        });
    }
    CHECK(places > 0);
    CHECK(places < kPlaces);
}
