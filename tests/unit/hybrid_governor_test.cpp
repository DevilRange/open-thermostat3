#include <doctest/doctest.h>

#include <initializer_list>

#include "hybrid_bench.h"

namespace {

using namespace ot3::hybrid;
using doctest::Approx;
using ot3::test::GovernorBench;
using ot3::test::HybridBench;
using ot3::test::kHybridOriginal;
using ot3::test::near;

TEST_CASE("hybrid governor: heat starts with enough demand in a room that is not too warm") {
    GovernorBench bench;
    SUBCASE("demand 3 K above the target is not enough") {
        bench.demand_c = 23.0F;
        CHECK(bench.run().state == State::Idle);
        CHECK_FALSE(bench.last.heat);
        CHECK(bench.last.flow_c == kFlowOffC);
        bench.demand_c = 23.1F;
    }
    SUBCASE("too warm by more than 0.1 K") {
        bench.set_error(-0.11F);
        CHECK(bench.run().state == State::Idle);
        bench.set_error(-0.1F);
    }
    SUBCASE("no demand") {
        bench.demand_c = kNoValue;
        CHECK(bench.run().state == State::Idle);
        bench.demand_c = 45.0F;
    }
    SUBCASE("target unknown") {
        bench.pass.in.target_c = kNoValue;
        CHECK(bench.run().state == State::Idle);
        bench.pass.in.target_c = 20.0F;
    }
    SUBCASE("room unknown is no obstacle") {
        bench.set_error(kNoValue);
    }
    CHECK(bench.run().state == State::Demand);
    CHECK(bench.last.heat);
}

TEST_CASE("hybrid governor: a burn that was too short is followed by a pause") {
    GovernorBench bench;
    bench.run();
    CHECK(bench.burn(181).state == State::Demand);  // long enough
    CHECK(bench.burn(179).state == State::OffLock);
    CHECK_FALSE(bench.last.heat);
    CHECK(bench.governor.holds_trim());

    SUBCASE("it ends after the pause time if the water has been cold for long enough") {
        CHECK(bench.run(299).state == State::OffLock);
        CHECK(bench.last.degree_minutes < -30.0F);
        CHECK(bench.run().state == State::Demand);
        CHECK_FALSE(bench.governor.holds_trim());
    }
    SUBCASE("with warm water it does not end") {
        bench.pass.in.boiler.flow_c = 60.0F;
        CHECK(bench.run(20'000).state == State::OffLock);
        CHECK(bench.last.degree_minutes == 50.0F);
    }
    SUBCASE("it ends when no heat is wanted") {
        bench.demand_c = 22.0F;
        CHECK(bench.run().state == State::Idle);
    }
}

TEST_CASE("hybrid governor: a burn that ends when it completes the minimum time leaves the burn hold on") {
    GovernorBench bench;
    bench.run();
    CHECK(bench.burn(180).state == State::BurnHold);  // spec 04, H9
    CHECK(bench.run(100).state == State::BurnHold);
    CHECK(bench.burn(200).state == State::Demand);
}

TEST_CASE("hybrid governor: a short burn is only noticed in the two seconds after it") {
    GovernorBench bench;
    bench.settings.heating_limit_k = 0.0F;
    bench.demand_c = 22.0F;  // idle, but the burner runs
    bench.burn(40);
    bench.run();
    bench.demand_c = 45.0F;
    CHECK(bench.run().state == State::Demand);
    CHECK(bench.run().state == State::Demand);
}

TEST_CASE("hybrid governor: degree-minutes") {
    GovernorBench bench;
    bench.run(60);
    CHECK(bench.last.degree_minutes == Approx(-15.0));
    bench.run(3600);
    CHECK(bench.last.degree_minutes == -200.0F);
    bench.pass.in.boiler.flow_c = kNoValue;
    CHECK(bench.run(10).degree_minutes == -200.0F);
    bench.pass.in.boiler.flow_c = 60.0F;
    bench.demand_c = kNoValue;
    CHECK(bench.run(10).degree_minutes == -200.0F);
    bench.demand_c = 45.0F;
    bench.pass.ch_burning = true;
    CHECK(bench.run().degree_minutes == 0.0F);  // a burn starts
    CHECK(bench.run(10).degree_minutes == 0.0F);
}

TEST_CASE("hybrid governor: a room that is 0.5 K too warm for 10 minutes ends the heat, also in a young burn") {
    GovernorBench bench;
    bench.run();
    bench.set_error(-0.5F);
    CHECK(bench.run(300).state == State::Demand);
    bench.set_error(-0.4F);
    bench.run();
    bench.set_error(-0.5F);
    CHECK(bench.run(550).state == State::Demand);
    bench.pass.ch_burning = true;
    CHECK(bench.run(50).state == State::BurnHold);
    CHECK(bench.run().state == State::Idle);
}

TEST_CASE("hybrid governor: heating limit with its hysteresis") {
    GovernorBench bench;
    bench.outside_mean_c = 17.0F;
    CHECK(bench.run().state == State::Demand);
    CHECK_FALSE(bench.last.heating_limited);
    bench.outside_mean_c = 17.1F;
    CHECK(bench.run().state == State::Idle);
    CHECK(bench.last.heating_limited);
    bench.outside_mean_c = 16.0F;
    CHECK(bench.run().heating_limited);
    SUBCASE("ends 1 K below") {
        bench.outside_mean_c = 15.9F;
    }
    SUBCASE("ends in a room more than 1 K too cold") {
        bench.set_error(1.1F);
    }
    SUBCASE("ends without an outside temperature") {
        bench.outside_mean_c = kNoValue;
    }
    SUBCASE("ends when it is switched off") {
        bench.settings.heating_limit_k = 0.01F;
    }
    CHECK_FALSE(bench.run().heating_limited);
    CHECK(bench.last.state == State::Demand);
}

TEST_CASE("hybrid governor: coasting ends when the room has cooled down") {
    GovernorBench bench;
    bench.set_error(-1.0F);
    bench.governor.start_coasting();
    CHECK(bench.run().coasting);
    CHECK(bench.last.state == State::Idle);
    SUBCASE("room at the target") {
        bench.set_error(-0.1F);
    }
    SUBCASE("room unknown") {
        bench.set_error(kNoValue);
    }
    CHECK_FALSE(bench.run().coasting);
    CHECK(bench.last.state == State::Demand);
}

TEST_CASE("hybrid governor: frost protection works while heating is off") {
    GovernorBench bench;
    bench.pass.in.heating_enabled = false;
    bench.pass.in.room_c = 6.0F;
    CHECK(bench.run().state == State::Idle);
    CHECK_FALSE(bench.last.heat);
    bench.pass.in.room_c = 5.9F;
    CHECK(bench.run().state == State::Frost);
    CHECK(bench.last.heat);
    CHECK(bench.last.flow_c == 35.0F);
    CHECK(bench.governor.holds_trim());
    bench.pass.in.room_c = 7.0F;
    CHECK(bench.run().state == State::Frost);
    bench.pass.in.room_c = 7.1F;
    CHECK(bench.run().state == State::Idle);
    CHECK_FALSE(bench.governor.holds_trim());
}

TEST_CASE("hybrid governor: how frost protection ends while heating is on") {
    GovernorBench bench;
    bench.pass.in.room_c = 5.0F;
    CHECK(bench.run().state == State::Frost);
    SUBCASE("warm enough: normal heating in the same call") {
        bench.pass.in.room_c = 7.1F;
        CHECK(bench.run().state == State::Demand);
    }
    SUBCASE("switched off: idle first") {
        bench.settings.frost_protection = false;
        CHECK(bench.run().state == State::Idle);
        CHECK(bench.run().state == State::Demand);
    }
    SUBCASE("room unknown: idle first") {
        bench.pass.in.room_c = kNoValue;
        CHECK(bench.run().state == State::Idle);
    }
}

// B77d is as in the original (design decision 77), so these hold with all fixes and without them.

TEST_CASE("hybrid B77d: frost protection asks for 35 degrees, whatever the cap of the emitters is") {
    for (const HybridDeviations& deviations : {kHybridOriginal, HybridDeviations{}}) {
        for (const float cap_c : {0.0F, 5.0F, 11.0F, 20.0F, 30.0F, 35.0F, 50.0F}) {
            for (const bool heating_enabled : {false, true}) {
                CAPTURE(cap_c);
                CAPTURE(heating_enabled);
                HybridBench bench({.emitter_cap_c = cap_c}, deviations);
                bench.inputs.heating_enabled = heating_enabled;
                bench.inputs.room_c = 5.0F;
                CHECK(bench.run(600).decision.state == State::Frost);
                CHECK(bench.run().decision.heat);
                CHECK(bench.run().decision.flow_c == 35.0F);
            }
        }
    }
}

TEST_CASE("hybrid B77d: after the frost protection the setpoint falls to the cap with the ramp") {
    for (const HybridDeviations& deviations : {kHybridOriginal, HybridDeviations{}}) {
        GovernorBench bench(deviations);
        bench.settings.emitter_cap_c = 30.0F;
        bench.set_error(15.0F);  // 5 degC
        CHECK(bench.run().flow_c == 35.0F);
        bench.pass.in.target_c = 9.0F;
        bench.set_error(1.0F);
        CHECK(bench.run().state == State::Demand);
        CHECK(bench.last.flow_c == near(35.0F - (3 * 1.5F / 60)));
        CHECK(bench.run(60).flow_c > 30.0F);
        CHECK(bench.run(10).flow_c == 30.0F);
    }
}

TEST_CASE("hybrid governor: heating switched off keeps the degree-minutes and restarts the ramp") {
    GovernorBench bench;
    bench.run(120);
    const float minutes = bench.last.degree_minutes;
    bench.pass.in.heating_enabled = false;
    CHECK(bench.run().state == State::Idle);
    CHECK_FALSE(bench.last.heat);
    CHECK(bench.last.flow_c == kFlowOffC);
    CHECK(bench.last.degree_minutes == minutes);
    bench.pass.in.heating_enabled = true;
    CHECK(bench.run().flow_c == Approx(30.0 + 1.5 / 60));
}

TEST_CASE("hybrid governor: defrosting of a heat pump holds the setpoint for 15 minutes") {
    GovernorBench bench;
    bench.settings.appliance = Appliance::HeatPump;
    bench.settings.min_burn_s = 0;
    bench.pass.in.boiler.flow_c = 40.0F;
    bench.run();
    bench.pass.ch_burning = true;
    bench.run(100);
    bench.pass.in.boiler.flow_c = 35.0F;
    CHECK(bench.run().state == State::Demand);
    bench.pass.in.boiler.flow_c = kNoValue;
    CHECK(bench.run().state == State::Demand);
    bench.pass.in.boiler.flow_c = 34.9F;
    const float held = bench.last.flow_c;
    CHECK(bench.run().state == State::Defrost);
    CHECK(bench.governor.holds_trim());
    bench.demand_c = kNoValue;  // not looked at
    CHECK(bench.run(899).state == State::Defrost);
    CHECK(bench.last.flow_c == held);
    SUBCASE("then normal heating") {
        bench.demand_c = 45.0F;
        CHECK(bench.run().state == State::Demand);
        CHECK(bench.last.heat);
    }
    SUBCASE("without a demand there is one call without a number, and without heat") {
        CHECK(bench.run().state == State::Demand);
        CHECK_FALSE(bench.last.heat);
        CHECK_FALSE(known(bench.last.flow_c));
        CHECK(bench.run().state == State::Idle);
        CHECK(bench.last.flow_c == kFlowOffC);
    }
    CHECK_FALSE(bench.governor.holds_trim());
}

TEST_CASE("hybrid governor: a slow fall of the water is no defrosting, and other appliances have none") {
    GovernorBench bench;
    bench.settings.min_burn_s = 0;
    bench.settings.appliance = Appliance::HeatPump;
    bench.run();
    bench.pass.ch_burning = true;
    bench.pass.in.boiler.flow_c = 50.0F;
    SUBCASE("slow") {
        for (int i = 0; i < 5; ++i) {
            bench.run(200);
            bench.pass.in.boiler.flow_c -= 4.0F;
        }
    }
    SUBCASE("gas boiler") {
        bench.settings.appliance = Appliance::CondensingGas;
        bench.run(100);
        bench.pass.in.boiler.flow_c = 30.0F;
    }
    CHECK(bench.run(200).state == State::Demand);
}

}  // namespace
