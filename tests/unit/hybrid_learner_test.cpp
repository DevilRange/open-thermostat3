#include "ot3/hybrid_learner.h"

#include <doctest/doctest.h>

#include <cstdint>

#include "hybrid_fixes.h"
#include "nothing_known.h"

namespace {

using namespace ot3::hybrid;
using doctest::Approx;

/// The learner alone, called every 10 seconds, in a cold night with the heating on.
struct LearnerBench {
    explicit LearnerBench(const HybridDeviations& deviations = ot3::test::kHybridOriginal) : learner(deviations) {
        pass.in.now_ms = 1000;
        pass.in.target_c = 20.0F;
        pass.in.hour = 23;
        pass.in.heating_enabled = true;
        pass.dt_s = 10.0F;
        set_error(0.2F);
        decision.state = State::Demand;
        decision.heat = true;
    }
    void set_error(float error_k) {
        pass.error_k = error_k;
        pass.in.room_c = pass.in.target_c - error_k;
    }
    bool run(int seconds) {
        bool assists = false;
        for (int i = 0; i < seconds; i += 10) {
            pass.in.now_ms = pass.in.now_ms + 10'000;
            assists = learner.step(pass, settings, decision, trim_k, held);
        }
        return assists;
    }
    /// From 23:00 to 03:00.
    void sleep() {
        for (const std::int8_t hour : {std::int8_t{23}, std::int8_t{0}, std::int8_t{1}, std::int8_t{2}}) {
            pass.in.hour = hour;
            run(3600);
        }
        pass.in.hour = 3;
        run(10);
    }
    float design() const { return learner.design_flow_c(settings); }

    Settings settings;
    CurveLearner learner;
    Pass pass = ot3::test::kNoPass;
    Decision decision;
    float trim_k = 2.0F;
    bool held = false;
};

TEST_CASE("hybrid learner: one kelvin per night in the direction of the trim") {
    LearnerBench bench;
    CHECK(bench.design() == 55.0F);
    SUBCASE("up") {
        bench.sleep();
        CHECK(bench.design() == 56.0F);
        bench.run(3500);
        CHECK(bench.design() == 56.0F);  // only once
        bench.sleep();
        CHECK(bench.design() == 57.0F);
    }
    SUBCASE("down") {
        bench.trim_k = -0.71F;
        bench.sleep();
        CHECK(bench.design() == 54.0F);
    }
    SUBCASE("a small trim is no reason") {
        bench.trim_k = 0.69F;
        bench.sleep();
        CHECK_FALSE(known(bench.learner.learned_flow_c()));
    }
}

TEST_CASE("hybrid learner: what does not count as a night") {
    LearnerBench bench;
    SUBCASE("setting off") {
        bench.settings.adapt_curve = false;
    }
    SUBCASE("no heat") {
        bench.decision.heat = false;
    }
    SUBCASE("pulsing") {
        bench.decision.state = State::PulseOn;
    }
    SUBCASE("room too cold") {
        bench.set_error(1.1F);
    }
    SUBCASE("room unknown") {
        bench.set_error(kNoValue);
    }
    bench.sleep();
    CHECK(bench.design() == 55.0F);
}

TEST_CASE("hybrid learner: a new target pauses the sum for 3 hours, an unknown one does not") {
    LearnerBench bench;
    bench.pass.in.hour = 21;
    bench.run(3600);
    bench.pass.in.target_c = 18.0F;
    SUBCASE("less than an hour is left") {
        bench.sleep();
        CHECK(bench.design() == 56.0F);  // 1 h and 10 s
    }
    SUBCASE("changed again at 23:10") {
        bench.pass.in.hour = 23;
        bench.run(600);
        bench.pass.in.target_c = 18.4F;
        bench.sleep();
        CHECK(bench.design() == 56.0F);
        bench.pass.in.target_c = 18.0F;
        bench.pass.in.hour = 0;
        bench.run(3600);
        bench.pass.in.hour = 3;
        bench.run(10);
        CHECK(bench.design() == 56.0F);
    }
    SUBCASE("unknown") {
        bench.pass.in.target_c = kNoValue;
        bench.run(10);
        bench.pass.in.target_c = 20.0F;
        bench.sleep();
        CHECK(bench.design() == 56.0F);
    }
}

TEST_CASE("hybrid learner: hours of the day do not count, an unknown hour neither") {
    LearnerBench bench;
    for (const std::int8_t hour : {std::int8_t{7}, std::int8_t{21}, kHourUnknown}) {
        bench.pass.in.hour = hour;
        bench.run(7200);
    }
    bench.pass.in.hour = 3;
    bench.run(10);
    CHECK(bench.design() == 55.0F);
}

TEST_CASE("hybrid learner: the first and the last hour of the night") {
    LearnerBench bench;
    SUBCASE("22") {
        bench.pass.in.hour = 22;
    }
    SUBCASE("6") {
        bench.pass.in.hour = 6;
    }
    bench.run(3600);
    bench.pass.in.hour = 3;
    bench.run(10);
    CHECK(bench.design() == 56.0F);
}

TEST_CASE("hybrid learner: limits of the learned flow") {
    LearnerBench bench;
    float highest = 85.0F;
    SUBCASE("boiler") {}
    SUBCASE("heat pump") {
        bench.settings.appliance = Appliance::HeatPump;
        highest = 60.0F;
    }
    SUBCASE("cap of the emitters") {
        bench.settings.emitter_cap_c = 45.0F;
        highest = 45.0F;
    }
    for (const float before : {highest - 0.5F, highest + 8.0F}) {  // a lowered limit acts at once, not by 1 K a night
        bench.learner.set_learned_flow(before);
        bench.sleep();
        CHECK(bench.design() == highest);
    }
    bench.trim_k = -2.0F;
    bench.learner.set_learned_flow(20.0F);
    bench.sleep();
    CHECK(bench.design() == (highest == 85.0F ? 35.0F : highest == 60.0F ? 30.0F : 28.0F));
}

/// The trim is at its limit and the room stays cold.
struct ReachBench : LearnerBench {
    explicit ReachBench(const HybridDeviations& deviations = ot3::test::kHybridOriginal) : LearnerBench(deviations) {
        pass.in.hour = 12;
        trim_k = 7.8F;
        set_error(1.2F);
    }
};

TEST_CASE("hybrid reach assist: raises the curve by 0.1 K per minute after 20 minutes") {
    ReachBench bench;
    CHECK_FALSE(bench.run(1200));
    CHECK(bench.design() == 55.0F);
    CHECK(bench.run(10));
    bench.run(590);
    CHECK(bench.design() == Approx(56.0));
    bench.pass.error_k = 0.8F;  // by a new target, the room stays cold
    CHECK(bench.run(10));       // goes on down to this error
    bench.pass.error_k = 0.79F;
    CHECK_FALSE(bench.run(10));
    bench.pass.error_k = 1.19F;
    CHECK_FALSE(bench.run(1300));  // but does not start there
}

TEST_CASE("hybrid reach assist: what prevents it") {
    ReachBench bench;
    SUBCASE("setting off") {
        bench.settings.adapt_curve = false;
    }
    SUBCASE("trim below its limit") {
        bench.trim_k = 7.7F;
    }
    SUBCASE("held") {
        bench.held = true;
    }
    SUBCASE("no normal heating") {
        bench.decision.state = State::PulseOn;
    }
    SUBCASE("room unknown") {
        bench.set_error(kNoValue);
    }
    CHECK_FALSE(bench.run(3000));
    CHECK(bench.design() == 55.0F);
}

TEST_CASE("hybrid reach assist: also in the burn hold, and it stops at the limit") {
    ReachBench bench;
    bench.decision.state = State::BurnHold;
    bench.learner.set_learned_flow(84.99F);
    CHECK(bench.run(1210));
    CHECK(bench.design() == 85.0F);
    CHECK(bench.run(100));
    CHECK(bench.design() == 85.0F);
}

TEST_CASE("hybrid reach assist: not while the room gets warmer or its rate is unknown") {
    ReachBench bench;
    SUBCASE("warmer") {
        for (int i = 0; i < 40; ++i) {
            bench.pass.in.room_c += 0.05F;  // per minute; the error is left as it is
            CHECK_FALSE(bench.run(60));
        }
    }
    SUBCASE("a rate over exactly 10 minutes counts") {
        bench.run(910);  // the last call is the third one that measures
        bench.pass.in.room_c = kNoValue;
        bench.run(590);
        bench.pass.in.room_c = 18.8F;
        CHECK(bench.run(10));
        return;
    }
    SUBCASE("rate unknown after a gap") {
        bench.run(1210);
        bench.pass.in.room_c = kNoValue;
        bench.run(700);
        bench.pass.in.room_c = 18.8F;
        CHECK_FALSE(bench.run(10));
        CHECK_FALSE(bench.run(290));
        CHECK(bench.run(10));
    }
}

constexpr HybridDeviations kTemporaryAssist = ot3::test::hybrid_with({&HybridDeviations::reach_assist_is_temporary});

/// The assist has added 3 K.
ReachBench with_assist() {
    ReachBench bench(kTemporaryAssist);
    bench.run(1200 + 1800);
    CHECK(bench.design() == Approx(58.0));
    return bench;
}

TEST_CASE("hybrid B139: the assist starts and rises as in the original, but nothing is learned") {
    ReachBench original;
    ReachBench bench(kTemporaryAssist);
    for (int i = 0; i < 300; ++i) {
        CHECK(original.run(10) == bench.run(10));
        CHECK(bench.design() == Approx(static_cast<double>(original.design())));
        CHECK_FALSE(known(bench.learner.learned_flow_c()));
    }
    CHECK(known(original.learner.learned_flow_c()));
    CHECK(bench.design() == Approx(58.0));
}

TEST_CASE("hybrid B139: the addition holds, and falls once the room is less than 0.3 K too cold") {
    ReachBench bench = with_assist();
    const float highest = bench.design();
    SUBCASE("holds between 0.3 K and the start of the assist") {
        for (const float error_k : {0.5F, 1.1F, 0.3F, kNoValue}) {
            CAPTURE(error_k);
            bench.set_error(error_k);
            CHECK_FALSE(bench.run(3600));
            CHECK(bench.design() == highest);
        }
    }
    SUBCASE("falls by 0.1 K per minute, down to 0") {
        bench.set_error(0.29F);
        CHECK_FALSE(bench.run(600));
        CHECK(bench.design() == Approx(57.0));
        bench.set_error(-1.0F);
        bench.decision.state = State::Idle;  // also while nothing is requested
        bench.decision.heat = false;
        bench.run(600);
        CHECK(bench.design() == Approx(56.0));
        bench.run(3600);
        CHECK(bench.design() == 55.0F);
        bench.decision.state = State::Demand;
        bench.set_error(1.2F);
        bench.run(1200 + 600);
        CHECK(bench.design() == Approx(56.0));  // from 0, not from below
    }
    SUBCASE("rises again from there") {
        bench.set_error(0.0F);
        bench.run(600);
        bench.set_error(1.2F);
        bench.run(1200);
        CHECK(bench.design() == Approx(57.0));
        bench.run(600);
        CHECK(bench.design() == Approx(58.0));
    }
}

TEST_CASE("hybrid B139: what ends the assist at once") {
    ReachBench bench = with_assist();
    SUBCASE("curve learning off") {
        bench.settings.adapt_curve = false;
        bench.run(10);
    }
    SUBCASE("heating off") {
        bench.pass.in.heating_enabled = false;
        bench.run(10);
    }
    SUBCASE("ended from outside") {
        bench.learner.end_assist();
    }
    CHECK(bench.design() == 55.0F);
}

TEST_CASE("hybrid B139: the curve stays within the limit of the learned flow") {
    ReachBench bench(kTemporaryAssist);
    float limit = 85.0F;
    SUBCASE("boiler") {
        bench.learner.set_learned_flow(84.0F);
    }
    SUBCASE("cap of the emitters") {
        bench.settings.emitter_cap_c = limit = 56.0F;
    }
    SUBCASE("heat pump") {
        bench.settings.appliance = Appliance::HeatPump;
        bench.settings.flow_at_design_c = 59.0F;
        limit = 60.0F;
    }
    bench.run(3600);
    CHECK(bench.design() == limit);
    bench.settings.emitter_cap_c = 50.0F;  // lowered while the assist is on; a heat pump keeps its own limit
    CHECK(bench.design() == (limit == 60.0F ? 60.0F : 50.0F));
}

TEST_CASE("hybrid B139: the night still learns one kelvin, without the addition") {
    ReachBench bench = with_assist();
    bench.set_error(0.5F);
    bench.sleep();
    CHECK(bench.learner.learned_flow_c() == 56.0F);
    CHECK(bench.design() == Approx(59.0));
}

TEST_CASE("hybrid B139: a lower target ends the assist, and the addition goes away") {
    ReachBench bench = with_assist();
    bench.pass.in.target_c = 18.0F;
    bench.set_error(-0.8F);
    bench.held = true;  // a recent change of the target
    CHECK_FALSE(bench.run(600));
    CHECK(bench.design() == Approx(57.0));
    bench.held = false;
    CHECK_FALSE(bench.run(1200));
    CHECK(bench.design() == Approx(55.0));
}

TEST_CASE("hybrid B139: the assist also works while the boiler pulses, but the night does not learn from it") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        ReachBench bench(is_fixed ? kTemporaryAssist : ot3::test::kHybridOriginal);
        for (int i = 0; i < 300; ++i) {
            bench.decision.state = i % 60 < 20 ? State::PulseOn : State::PulseOff;
            CHECK(bench.run(10) == (is_fixed && i >= 120));
        }
        CHECK(bench.design() == Approx(is_fixed ? 58.0 : 55.0));
        for (const State state : {State::OffLock, State::Idle, State::Frost, State::Defrost}) {
            bench.decision.state = state;
            CHECK_FALSE(bench.run(10));
        }
        bench.decision.state = State::PulseOff;
        bench.set_error(0.5F);
        bench.sleep();
        CHECK_FALSE(known(bench.learner.learned_flow_c()));
    }
}

}  // namespace
