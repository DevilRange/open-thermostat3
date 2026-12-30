#include <doctest/doctest.h>

#include "hybrid_bench.h"

namespace {

using namespace ot3::hybrid;
using doctest::Approx;
using ot3::test::GovernorBench;
using ot3::test::near;

TEST_CASE("hybrid governor: the setpoint rises slowly from the water temperature and falls faster") {
    GovernorBench bench;
    bench.run(60);
    CHECK(bench.last.flow_c == Approx(31.5));
    bench.demand_c = 30.0F;
    bench.run(10);
    CHECK(bench.last.flow_c == Approx(31.5 - 0.75));
    bench.run(60);
    CHECK(bench.last.flow_c == Approx(30.0));
}

TEST_CASE("hybrid governor: where the ramp starts") {
    GovernorBench bench;
    SUBCASE("cold water: at the demand") {
        bench.pass.in.boiler.flow_c = 20.0F;
        CHECK(bench.run().flow_c == 45.0F);
    }
    SUBCASE("water unknown: at the demand") {
        bench.pass.in.boiler.flow_c = kNoValue;
        CHECK(bench.run().flow_c == 45.0F);
    }
    SUBCASE("water hotter than the demand: at the demand") {
        bench.pass.in.boiler.flow_c = 60.0F;
        CHECK(bench.run().flow_c == 45.0F);
    }
}

TEST_CASE("hybrid governor: when the ramp is gentle, normal, or left out") {
    GovernorBench bench;
    float expected = 30.0F;
    SUBCASE("a room that is far too cold: no ramp") {
        bench.set_error(2.1F);
        expected = 45.0F;
    }
    SUBCASE("a heat pump always has its ramp") {
        bench.set_error(2.1F);
        bench.settings.appliance = Appliance::HeatPump;
        expected = 31.5F;
    }
    SUBCASE("gentle in the first 48 h, also in a cold room") {
        bench.governor.set_demand_hours(40.0F);
        bench.set_error(2.1F);
        expected = 31.0F;
    }
    SUBCASE("gentle if it looks like a heat pump") {
        bench.pass.in.heat_pump_likely = true;
        expected = 31.0F;
    }
    SUBCASE("but not if the setting says that it is an oil boiler") {
        bench.pass.in.heat_pump_likely = true;
        bench.settings.appliance = Appliance::OtherBoiler;
        expected = 31.5F;
    }
    SUBCASE("a slower setting is kept") {
        bench.pass.in.heat_pump_likely = true;
        bench.settings.ramp_k_per_min = 0.5F;
        expected = 30.5F;
    }
    CHECK(bench.run(60).flow_c == near(expected));
    CHECK(bench.governor.demand_hours() > 0.0F);
}

TEST_CASE("hybrid governor: during the minimum burn time the setpoint stays above the water") {
    GovernorBench bench;
    bench.run();
    bench.pass.ch_burning = true;
    bench.pass.in.boiler.flow_c = 50.0F;
    CHECK(bench.run(180).state == State::BurnHold);
    CHECK(bench.last.flow_c == 52.0F);
    bench.pass.in.boiler.flow_c = 40.0F;
    bench.pass.in.now_ms = bench.pass.in.now_ms - 1000;
    CHECK(bench.run().flow_c == 45.0F);
    bench.pass.in.boiler.flow_c = kNoValue;
    bench.pass.in.now_ms = bench.pass.in.now_ms - 1000;
    CHECK(bench.run().flow_c == 45.0F);
    CHECK(bench.run().state == State::Demand);
}

TEST_CASE("hybrid governor: after two burns of less than a minute the margin is larger") {
    GovernorBench bench;
    bench.settings.min_burn_s = 60;
    bench.settings.min_off_s = 0;
    bench.settings.release_degree_minutes = -50.0F;  // the pause ends at once
    bench.pass.in.boiler.flow_c = 50.0F;
    bench.run();
    float margin = 2.0F;
    SUBCASE("two short burns") {
        bench.burn(59);
        bench.run(5);
        bench.burn(20);
        margin = 5.0F;
    }
    SUBCASE("only the last one was short") {
        bench.burn(60);
        bench.run(5);
        bench.burn(20);
    }
    SUBCASE("only the one before was short") {
        bench.burn(20);
        bench.run(5);
        bench.burn(60);
    }
    SUBCASE("one burn so far") {
        bench.burn(20);
    }
    bench.run(5);
    bench.pass.ch_burning = true;
    CHECK(bench.run().state == State::BurnHold);
    CHECK(bench.last.flow_c == 50.0F + margin);
}

TEST_CASE("hybrid governor: fixed limits of the setpoint") {
    GovernorBench bench;
    bench.pass.in.boiler.flow_c = kNoValue;  // no ramp at the start
    SUBCASE("cap of the emitters") {
        bench.settings.emitter_cap_c = 40.0F;
        CHECK(bench.run().flow_c == 40.0F);
    }
    SUBCASE("CH maximum") {
        bench.settings.emitter_cap_c = 50.0F;
        bench.settings.ch_max_c = 44.0F;
        CHECK(bench.run().flow_c == 44.0F);
    }
    SUBCASE("a CH maximum of 10 means no heat") {
        bench.settings.ch_max_c = 10.0F;
        CHECK_FALSE(bench.run().heat);
        CHECK(bench.last.state == State::Demand);
    }
    SUBCASE("floor of the boiler, only while it burns") {
        bench.settings.boiler_floor_c = 50.0F;
        CHECK(bench.run().flow_c == 45.0F);
        bench.pass.ch_burning = true;
        CHECK(bench.run().flow_c == 50.0F);
        bench.demand_c = 60.0F;
        CHECK(bench.run().flow_c == 60.0F);
    }
}

TEST_CASE("hybrid governor: condensing guard") {
    GovernorBench bench;
    bench.settings.min_burn_s = 0;
    bench.set_error(0.2F);
    bench.pass.in.boiler.flow_c = kNoValue;
    bench.pass.in.boiler.return_c = 53.0F;
    bench.pass.ch_burning = true;
    // The first step is due 5 minutes after the start of the clock, the next ones every 5 minutes.
    CHECK_FALSE(bench.run(290).condensing_guard);
    CHECK(bench.run(10).condensing_guard);
    CHECK(bench.run(60).flow_c == Approx(44.5));
    CHECK(bench.run(6000).flow_c == Approx(37.0));  // 8 K at most
    SUBCASE("not in a room that is not settled, but it stays") {
        bench.set_error(0.3F);
        CHECK(bench.run(1000).flow_c == Approx(37.0));
    }
    SUBCASE("a cool return raises it again, up to the demand") {
        bench.pass.in.boiler.return_c = 40.0F;
        bench.run(3000);
        CHECK(bench.last.flow_c > 38.0F);
        CHECK(bench.last.flow_c < 44.0F);
        CHECK_FALSE(bench.run(3000).condensing_guard);
        CHECK(bench.last.flow_c == Approx(45.0));
    }
    SUBCASE("not for other appliances") {
        bench.settings.appliance = Appliance::OtherBoiler;
    }
    SUBCASE("not when switched off") {
        bench.settings.condensing_return_c = 0.0F;
    }
    const bool stays =
        bench.settings.appliance == Appliance::CondensingGas && bench.settings.condensing_return_c > 0.0F;
    if (!stays) {
        CHECK_FALSE(bench.run().condensing_guard);
    }
}

TEST_CASE("hybrid governor: learns the steady flow and the lowest flow of the boiler") {
    GovernorBench bench;
    bench.settings.min_burn_s = 0;
    bench.pass.in.boiler.flow_c = 45.0F;
    bench.pass.in.boiler.modulation_percent = 20.0F;
    bench.pass.in.boiler.min_modulation_percent = 14.0F;
    bench.run();
    bench.pass.ch_burning = true;
    bench.run(121);
    CHECK_FALSE(known(bench.governor.burns().steady_flow_c()));
    SUBCASE("settled") {
        bench.run();
        CHECK(bench.governor.burns().steady_flow_c() == 45.0F);
        CHECK(bench.governor.burns().lowest_flow_c() == Approx(45.0 * 0.8 - 3));
    }
    SUBCASE("not while the setpoint is far from the demand") {
        bench.demand_c = 47.1F;
        bench.run();
        CHECK_FALSE(known(bench.governor.burns().steady_flow_c()));
    }
    SUBCASE("no lowest flow close to the minimum or the maximum, or without data") {
        SUBCASE("minimum") {
            bench.pass.in.boiler.min_modulation_percent = 15.0F;
        }
        SUBCASE("maximum") {
            bench.pass.in.boiler.modulation_percent = 95.0F;
        }
        SUBCASE("unknown") {
            bench.pass.in.boiler.min_modulation_percent = kNoValue;
        }
        SUBCASE("implausibly low") {
            bench.pass.in.boiler.modulation_percent = 30.0F;
        }
        SUBCASE("implausibly high") {
            bench.pass.in.boiler.flow_c = 109.0F;
            bench.pass.in.boiler.modulation_percent = 10.0F;
            bench.pass.in.boiler.min_modulation_percent = 1.0F;
        }
        bench.run();
        CHECK(known(bench.governor.burns().steady_flow_c()));
        CHECK_FALSE(known(bench.governor.burns().lowest_flow_c()));
    }
}

}  // namespace
