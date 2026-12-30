#include "ot3/hybrid_pulse.h"

#include <doctest/doctest.h>

#include "hybrid_bench.h"

namespace {

using namespace ot3::hybrid;
using doctest::Approx;
using ot3::test::GovernorBench;

void check_times(PulseTimes times, unsigned on_s, unsigned off_s) {
    CHECK(times.on_s == on_s);
    CHECK(times.off_s == off_s);
}

TEST_CASE("hybrid pulse times: shortest burn, share of the period, shortest pause") {
    // 6 cycles per hour: a period of 600 s, of which 180 s are the shortest phase.
    check_times(pulse_times(180, 6, 0.5F), 300, 300);
    check_times(pulse_times(180, 6, 0.29F), 180, 440);
    check_times(pulse_times(180, 6, 0.2F), 180, 720);
    check_times(pulse_times(180, 6, 0.0F), 180, 1200);  // two periods at most
    check_times(pulse_times(180, 6, 0.75F), 540, 180);
    check_times(pulse_times(180, 6, 1.0F), 1200, 180);
    check_times(pulse_times(60, 0, 0.5F), 300, 300);  // shortest burn 180 s, 0 cycles count as 6
    check_times(pulse_times(900, 12, 0.5F), 900, 600);
    check_times(pulse_times(900, 12, 1.0F), 900, 0);
}

/// Heat is needed, but only 0.5 of what the boiler gives without cycling: demand 36, steady 45, base 27.
struct PulseBench : GovernorBench {
    PulseBench() {
        demand_c = 36.0F;
        pass.in.boiler.on_off_control_allowed = true;
        governor.burns().set_steady_flow(45.0F);
        governor.burns().set_lowest_flow(42.0F);
    }
    void start_pulsing() {
        CHECK(run(302).state == State::Demand);
        CHECK(run().state == State::PulseOn);
    }
};

TEST_CASE("hybrid pulse: starts after 5 minutes of low load without a flame") {
    PulseBench bench;
    bench.start_pulsing();
    CHECK(bench.last.flow_c == 42.0F);  // at once, without a ramp
    CHECK_FALSE(known(bench.last.duty_percent));
    CHECK(bench.run().duty_percent == Approx(50.0));
}

TEST_CASE("hybrid B72: between two pulses heat is still requested") {
    PulseBench bench;
    bench.start_pulsing();
    bool has_paused = false;
    for (int i = 0; i < 1800; ++i) {
        has_paused = bench.run().state == State::PulseOff || has_paused;
        CHECK_FALSE(bench.governor.has_no_demand());
    }
    CHECK(has_paused);
}

TEST_CASE("hybrid pulse: what prevents it") {
    PulseBench bench;
    SUBCASE("setting") {
        bench.settings.pulse_at_low_load = false;
    }
    SUBCASE("boiler") {
        bench.pass.in.boiler.on_off_control_allowed = false;
    }
    SUBCASE("steady flow unknown") {
        bench.governor.burns().set_steady_flow(kNoValue);
    }
    SUBCASE("steady flow too close to the base") {
        bench.governor.burns().set_steady_flow(32.0F);
    }
    SUBCASE("load of 0.85") {
        bench.demand_c = 27.0F + 0.8501F * 18.0F;
    }
    CHECK(bench.run(400).state == State::Demand);
}

TEST_CASE("hybrid pulse: a high load in between starts the wait again") {
    PulseBench bench;
    bench.run(200);
    bench.demand_c = 45.0F;
    bench.run();
    bench.demand_c = 36.0F;
    CHECK(bench.run(301).state == State::Demand);
    CHECK(bench.run().state == State::PulseOn);
}

TEST_CASE("hybrid pulse: the setpoint of the on phase") {
    PulseBench bench;
    SUBCASE("lowest flow of the boiler unknown: its steady flow") {
        bench.governor.burns().set_lowest_flow(kNoValue);
        bench.start_pulsing();
        CHECK(bench.last.flow_c == 45.0F);
    }
    SUBCASE("at least 2 K above the demand") {
        bench.demand_c = 41.0F;
        bench.start_pulsing();
        CHECK(bench.last.flow_c == 43.0F);
    }
    SUBCASE("a heat pump keeps its ramp") {
        bench.settings.appliance = Appliance::HeatPump;
        bench.start_pulsing();
        CHECK(bench.last.flow_c < 38.0F);
    }
}

TEST_CASE("hybrid pulse: phases of 300 s, the on phase longer by the time until the burner lights") {
    PulseBench bench;
    bench.start_pulsing();
    bench.run(19);
    bench.pass.ch_burning = true;
    CHECK(bench.run(300).state == State::PulseOn);
    bench.run();
    CHECK(bench.last.state == State::PulseOff);
    CHECK_FALSE(bench.last.heat);
    bench.pass.ch_burning = false;
    CHECK(bench.run(279).state == State::PulseOff);
    CHECK(bench.run().state == State::PulseOn);
}

TEST_CASE("hybrid pulse: without a flame the on phase is twice as long, the pause at least 30 s") {
    PulseBench bench;
    bench.start_pulsing();
    CHECK(bench.run(599).state == State::PulseOn);
    CHECK(bench.run().state == State::PulseOff);
    CHECK(bench.run(29).state == State::PulseOff);
    CHECK(bench.run().state == State::PulseOn);
}

TEST_CASE("hybrid pulse: not more starts in an hour than allowed") {
    PulseBench bench;
    bench.settings.max_cycles_per_h = 0;
    bench.start_pulsing();
    CHECK(bench.run(600).state == State::PulseOff);
    CHECK(bench.run(4000).state == State::PulseOff);
    bench.settings.max_cycles_per_h = 1;
    CHECK(bench.run(4000).state == State::PulseOn);
}

TEST_CASE("hybrid pulse: how it ends") {
    PulseBench bench;
    bench.start_pulsing();
    SUBCASE("no heat wanted") {
        bench.demand_c = 23.0F;
        CHECK(bench.run().state == State::Idle);
        CHECK_FALSE(known(bench.last.duty_percent));
    }
    SUBCASE("the boiler no longer allows it") {
        bench.pass.in.boiler.on_off_control_allowed = false;
        CHECK(bench.run().state == State::Demand);
    }
    SUBCASE("the steady flow is too close to the base") {
        bench.governor.burns().set_steady_flow(29.0F);
        CHECK(bench.run().state == State::Demand);
    }
    SUBCASE("more than 90 % load for 10 minutes") {
        bench.demand_c = 44.0F;
        bench.run(500);
        CHECK(bench.last.duty_percent == Approx(100.0 * 17 / 18));
        bench.demand_c = 40.0F;
        bench.run();
        bench.demand_c = 50.0F;
        CHECK(bench.run(601).duty_percent == 100.0F);
        CHECK(bench.last.state != State::Demand);
        CHECK(bench.run().state == State::Demand);
    }
}

}  // namespace
