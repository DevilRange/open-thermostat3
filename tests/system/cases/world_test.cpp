// The world around the thermostat, seen through what reaches it.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <vector>

#include "controllers.h"
#include "simulation.h"

namespace ot3::sim {
namespace {

/// Notes what it gets and sends nothing.
class Listener final : public Thermostat {
public:
    struct Notes {
        std::vector<StepInput> steps;
        std::vector<StartReason> starts;
    };
    explicit Listener(Notes& notes) : notes_(notes) {}

    void start(StartReason reason, const StepInput& /*first*/) override { notes_.starts.push_back(reason); }
    void step(const StepInput& input, std::vector<std::uint8_t>& /*to_stm32*/) override {
        notes_.steps.push_back(input);
        notes_.steps.back().from_stm32 = {};  // the bytes live only during the call
    }
    [[nodiscard]] ThermostatState state() const override { return {}; }

private:
    Notes& notes_;
};

Listener::Notes listen(const Scenario& scenario) {
    Listener::Notes notes;
    static_cast<void>(run(scenario, [&notes] { return std::make_unique<Listener>(notes); }));
    return notes;
}

constexpr std::int64_t kThursdayMorning = 1799918400;  // 14 January 2027, 10:20 local time

Scenario seconds(int count) {
    Scenario scenario;
    scenario.start_unix_s = kThursdayMorning;
    scenario.duration_ms = count * kSecondMs;
    return scenario;
}

TEST_CASE("the counter wraps, and starts at 0 after a restart") {
    Scenario scenario = seconds(30).at(20 * kSecondMs, Knob::RestartS, 2);
    scenario.counter_start_ms = 0U - 10'000U;
    const Listener::Notes notes = listen(scenario);
    REQUIRE(notes.steps.size() == 250);
    CHECK(notes.steps[0].now_ms == 0U - 10'000U);
    CHECK(notes.steps[99].now_ms == 0U - 100U);
    CHECK(notes.steps[100].now_ms == 0);
    CHECK(notes.steps[199].now_ms == 9900);
    CHECK(notes.steps[200].now_ms == 0);  // after 2 s of being off and 3 s of starting
    CHECK(notes.steps[249].now_ms == 4900);
    REQUIRE(notes.starts.size() == 2);
    CHECK(notes.starts[0] == StartReason::PowerOn);
    CHECK(notes.starts[1] == StartReason::Restart);
}

TEST_CASE("the clock comes from the network and can be wrong") {
    const Listener::Notes notes = listen(seconds(30)
                                             .at(0, Knob::Network, 0)
                                             .at(10 * kSecondMs, Knob::Network, 1)
                                             .at(20 * kSecondMs, Knob::ClockErrorS, 3600));
    CHECK_FALSE(notes.steps[149].clock.valid);
    CHECK(notes.steps[150].clock.valid);
    CHECK(notes.steps[150].clock.hour == 10);
    CHECK(notes.steps[150].clock.unix_s == kThursdayMorning + 15);
    CHECK(notes.steps[200].clock.hour == 11);
}

TEST_CASE("settings are announced when they change") {
    const Listener::Notes notes = listen(seconds(5).at(2000, Knob::ChMinC, 40).at(3000, Knob::ChMinC, 40));
    CHECK(notes.steps[0].settings_changed);
    CHECK_FALSE(notes.steps[1].settings_changed);
    CHECK(notes.steps[20].settings_changed);
    CHECK(notes.steps[20].settings.ch_min_c == 40.0F);
    CHECK_FALSE(notes.steps[30].settings_changed);
}

TEST_CASE("schedule and hold set the room setpoint") {
    Scenario scenario = seconds(8 * 3600);
    scenario.at(0, Knob::TickMs, 1000).at(0, Knob::ScheduleProgram, 1);
    scenario.at(kHourMs, Knob::TargetC, 23);
    scenario.at(2 * kHourMs, Knob::HoldC, 15).at(2 * kHourMs, Knob::HoldMinutes, 30);
    const Listener::Notes notes = listen(scenario);
    const auto setpoint_at = [&notes](double hours) {
        return notes.steps.at(static_cast<std::size_t>(hours * 3600.0)).settings.room_setpoint_c;
    };
    CHECK(setpoint_at(0.5) == 18.0F);  // the point of 08:30
    CHECK(setpoint_at(1.5) == 23.0F);  // by hand, until the next point
    CHECK(setpoint_at(2.25) == 15.0F);
    CHECK(setpoint_at(2.75) == 23.0F);
    CHECK(setpoint_at(5.8) == 21.5F);  // the point of 16:00
}

TEST_CASE("values arrive from every source, and not without network") {
    const Listener::Notes notes =
        listen(seconds(1200).at(0, Knob::OutsideSource, 4).at(600 * kSecondMs, Knob::Network, 0));
    int pushed_before = 0;
    int pushed_after = 0;
    int ble = 0;
    int weather = 0;
    for (std::size_t i = 0; i < notes.steps.size(); ++i) {
        const StepInput& step = notes.steps[i];
        (i < 6040 ? pushed_before : pushed_after) += step.pushed_room_c ? 1 : 0;
        ble += step.ble_c ? 1 : 0;
        weather += step.weather_c ? 1 : 0;
    }
    CHECK(pushed_before >= 10);
    CHECK(pushed_after == 0);
    CHECK(ble == 20);
    CHECK(weather == 1);
}

TEST_CASE("the same scenario gives the same run") {
    const Scenario scenario = seconds(3600).at(0, Knob::RoomStartC, 17).at(600 * kSecondMs, Knob::Line, 3);
    const std::uint64_t first = run(scenario, stand_in()).summary.fingerprint;
    CHECK(first == run(scenario, stand_in()).summary.fingerprint);
    Scenario other = scenario;
    other.seed = 2;
    CHECK(first != run(other, stand_in()).summary.fingerprint);
}

TEST_CASE("a heated house keeps its temperature on a winter day") {
    Scenario scenario = seconds(24 * 3600).at(0, Knob::OutsideMeanC, -2).at(0, Knob::RoomStartC, 18);
    Simulation simulation{scenario.at(0, Knob::TickMs, 1000), stand_in()};
    double lowest_c = 100.0;
    double highest_c = 0.0;
    while (!simulation.finished()) {
        simulation.tick();
        if (simulation.truth().now_ms > 12 * kHourMs) {
            lowest_c = std::min(lowest_c, simulation.truth().air_c);
            highest_c = std::max(highest_c, simulation.truth().air_c);
        }
    }
    CHECK(lowest_c > 20.0);
    CHECK(highest_c < 22.5);
    CHECK(simulation.rules().violations().empty());
    // The house needs less than the lowest flame gives, so the burner cycles. 96 = every 15 minutes, with 3 of rest.
    CHECK(simulation.recorder().summary().burns > 3);
    CHECK(simulation.recorder().summary().burns < 96);
}

}  // namespace
}  // namespace ot3::sim
