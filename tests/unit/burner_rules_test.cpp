// F05, burner protection: its rules, one by one. Every expected value is from docs/features/F05-burner-protection.md.
#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <limits>

#include "burner_rig.h"

namespace {

using namespace ot3::control;
using namespace ot3::test;
using Release = ProtectionNotes::Release;

constexpr float kNan = std::numeric_limits<float>::quiet_NaN();

TEST_CASE("F05 levels: rest, comfort limit and margin") {
    CHECK_FALSE(protection_level({}).has_value());
    CHECK_FALSE(protection_level({.level = 4}).has_value());
    CHECK_FALSE(protection_level({.level = 255, .rest_minutes = 20, .limit_k = 0.2F}).has_value());
    struct Row {
        std::uint8_t level;
        std::uint32_t rest_min;
        float limit_k;
        float margin_k;
    };
    for (const Row& row : {Row{1, 20, 0.15F, 1.0F}, Row{2, 25, 0.15F, 2.0F}, Row{3, 40, 0.15F, 3.0F}}) {
        CAPTURE(static_cast<int>(row.level));
        CHECK(level_of(row.level).rest_ms == row.rest_min * 60'000);
        CHECK(level_of(row.level).limit_k == row.limit_k);
        CHECK(level_of(row.level).margin_k == row.margin_k);
    }
}

TEST_CASE("F05 levels: the user's own rest and limit, held within their ranges") {
    const auto rest_min = [](std::uint8_t minutes) {
        return protection_level({.level = 2, .rest_minutes = minutes}).value().rest_ms / 60'000;
    };
    CHECK(rest_min(0) == 25);
    CHECK(rest_min(1) == 10);
    CHECK(rest_min(10) == 10);
    CHECK(rest_min(45) == 45);
    CHECK(rest_min(255) == 45);
    const auto limit_k = [](float wanted_k) {
        return protection_level({.level = 1, .limit_k = wanted_k}).value().limit_k;
    };
    CHECK(limit_k(0.0F) == 0.15F);
    CHECK(limit_k(0.01F) == 0.1F);
    CHECK(limit_k(0.4F) == 0.4F);
    CHECK(limit_k(9.0F) == 0.5F);
    CHECK(limit_k(-1.0F) == 0.15F);
    CHECK(limit_k(kNan) == 0.15F);
}

TEST_CASE("F05: the first heat after a start is let through, also below the margin") {
    BurnerRig rig;
    rig.ask_for(37.5F);
    CHECK(rig.run(10) == 0);
}

TEST_CASE("F05 rules 2 and 3: after a burn it rests, from the last flame") {
    for (const Algorithm algorithm : {Algorithm::Pid, Algorithm::Curve, Algorithm::ConstantFlow}) {
        for (const std::uint8_t number : {std::uint8_t{1}, std::uint8_t{2}, std::uint8_t{3}}) {
            CAPTURE(static_cast<int>(algorithm));
            CAPTURE(static_cast<int>(number));
            BurnerRig rig(algorithm);
            rig.level = level_of(number);
            const int rest_s = static_cast<int>(rig.level.rest_ms / 1000);
            CHECK(rig.burn(kShortBurnS) == 0);
            CHECK(rig.run(29) == 0);  // the request is not taken away yet
            CHECK(rig.run(rest_s - 30) == rest_s - 30);
            CHECK_FALSE(rig.step());  // the rest is over: this pass is `rest_s` after the last flame
            CHECK(rig.notes.release == Release::RestOver);
            CHECK(rig.run(600) == 0);
        }
    }
}

TEST_CASE("F05 rule 2: a burn under 15 s brings no rest") {
    BurnerRig shorter(Algorithm::Curve);
    (void)shorter.burn(14);
    CHECK(shorter.run(600) == 0);
    BurnerRig longer(Algorithm::Curve);
    (void)longer.burn(15);
    CHECK(longer.run(600) == 571);
}

TEST_CASE("F05 rule 2: a flame that comes back within 30 s goes on with the same burn") {
    BurnerRig rig(Algorithm::Curve);
    for (int flicker = 0; flicker < 20; ++flicker) {
        CHECK(rig.burn(5) == 0);
        CHECK(rig.run(28) == 0);
    }
    (void)rig.burn(5);
    CHECK(rig.run(60) == 31);  // so many short flames together are longer than 15 s
}

TEST_CASE("F05 rule 2: no burn without `ch_active`, without a flame or while no heat is let through") {
    for (const bool flame : {true, false}) {
        BurnerRig rig(Algorithm::Curve);
        rig.pass.boiler = {.flame = flame, .ch_active = !flame, .dhw_active = false};
        CHECK(rig.run(1200) == 0);
        rig.pass.boiler = {};
        CHECK(rig.run(1200) == 0);
    }
    BurnerRig plate(Algorithm::Curve);  // the boiler keeps its hot-water plate warm
    plate.ask_for_nothing();
    (void)plate.run(5);
    (void)plate.burn(300);
    (void)plate.run(60);
    plate.ask_for(50.0F);
    CHECK(plate.run(600) == 0);
}

TEST_CASE("F05 rule 2: a burn that the thermostat ends is followed by a rest too") {
    BurnerRig rig(Algorithm::Curve);
    rig.flame(true);
    (void)rig.run(600);
    rig.ask_for_nothing();
    rig.cool_by(-0.2F);
    (void)rig.run(3);  // the flame goes out some seconds after the request
    rig.flame(false);
    CHECK(rig.run(300) == 0);
    rig.ask_for(50.0F);
    CHECK(rig.run(60) == 60);
}

TEST_CASE("F05 rule 2: no rest that the comfort limit would end almost at once") {
    for (const auto& [too_cool_k, rests] : {std::pair{0.09F, true}, std::pair{0.11F, false}, std::pair{0.4F, false}}) {
        CAPTURE(too_cool_k);
        BurnerRig rig(Algorithm::Curve);
        rig.cool_by(too_cool_k);
        (void)rig.burn(600);
        CHECK((rig.run(60) > 0) == rests);
    }
}

TEST_CASE("F05 rule 3: a room that is too cool ends the rest at once") {
    for (const Algorithm algorithm : {Algorithm::Pid, Algorithm::Curve}) {
        BurnerRig rig(algorithm);
        rig.begin_rest();
        CHECK(rig.held);
        rig.cool_by(0.14F);
        CHECK(rig.step());
        rig.cool_by(0.16F);
        CHECK_FALSE(rig.step());
        CHECK(rig.notes.release == Release::RoomTooCool);
        rig.cool_by(0.1F);
        CHECK(rig.run(600) == 0);  // and it does not come back
    }
}

TEST_CASE("F05 rule 3: a rest that is over in a room that is too cool counts as ended by the room") {
    BurnerRig rig;
    rig.begin_rest();
    (void)rig.run((25 * kMinuteS) - 31);
    CHECK(rig.held);
    rig.cool_by(0.16F);
    CHECK_FALSE(rig.step());
    CHECK(rig.notes.release == Release::RoomTooCool);
}

TEST_CASE("F05: with moved switching points the comfort limit follows the larger one, but not for the PID") {
    struct Case {
        Algorithm algorithm;
        float switch_on_k;
        float switch_off_k;
        float limit_k;  // 0.15 less by how much the points were moved up
    };
    for (const Case& now :
         {Case{Algorithm::Curve, -0.15F, 0.15F, 0.15F}, Case{Algorithm::Curve, 0.1F, 0.15F, -0.1F},
          Case{Algorithm::Curve, -0.15F, 0.35F, -0.05F}, Case{Algorithm::ConstantFlow, 0.25F, 0.8F, -0.5F},
          Case{Algorithm::Curve, -0.5F, 0.0F, 0.15F}, Case{Algorithm::Pid, 0.5F, 0.8F, 0.15F}}) {
        CAPTURE(now.switch_on_k);
        CAPTURE(now.switch_off_k);
        BurnerRig rig(now.algorithm);
        rig.pass.switch_on_k = now.switch_on_k;
        rig.pass.switch_off_k = now.switch_off_k;
        rig.cool_by(now.limit_k - 0.1F);
        rig.begin_rest();
        CHECK(rig.held);
        rig.cool_by(now.limit_k - 0.01F);
        CHECK(rig.step());
        rig.cool_by(now.limit_k + 0.01F);
        CHECK_FALSE(rig.step());
    }
}

TEST_CASE("F05 rule 4: a raised target ends the rest at once") {
    BurnerRig rig(Algorithm::Curve);
    rig.begin_rest();
    CHECK(rig.held);
    rig.raise_by(0.1F);
    CHECK_FALSE(rig.step());
    CHECK(rig.notes.release == Release::TargetRaised);
    CHECK(rig.run(600) == 0);
}

TEST_CASE("F05 rule 4: every step of 0.1 K up is seen, none down, and none that leaves the room warm enough") {
    int seen = 0;
    for (int tenths = 100; tenths < 300; ++tenths) {
        CAPTURE(tenths);
        const float lower_c = static_cast<float>(tenths) / 10.0F;
        const float upper_c = static_cast<float>(tenths + 1) / 10.0F;
        BurnerRig up(Algorithm::Curve);
        up.pass.target_c = lower_c;
        up.pass.room_c = 10.0F + (lower_c - 10.0F);
        up.begin_rest();
        REQUIRE(up.held);
        up.pass.target_c = upper_c;
        seen += up.step() ? 0 : 1;

        BurnerRig down(Algorithm::Curve);
        down.pass.target_c = upper_c;
        down.pass.room_c = upper_c - 0.09F;
        down.begin_rest();
        REQUIRE(down.held);
        down.pass.target_c = lower_c;
        CHECK(down.step());
    }
    CHECK(seen == 200);

    BurnerRig warm(Algorithm::Curve);
    warm.cool_by(-0.5F);
    warm.begin_rest();
    warm.raise_by(0.5F);
    CHECK(warm.step());
}

TEST_CASE("F05 rule 4: raised around the end of a burn, seconds after the last flame") {
    for (const Algorithm algorithm : {Algorithm::Pid, Algorithm::Curve}) {
        for (const int raised_s : {-5, 0, 3, 10, 31}) {
            CAPTURE(raised_s);
            BurnerRig rig(algorithm);
            int held_after_raise_s = 0;
            rig.cool_by(-0.04F);  // so that the raise counts, but the room stays far from the comfort limit
            for (int second = -kShortBurnS; second < 1800; ++second) {
                rig.flame(second <= 0);
                if (second == raised_s) {
                    rig.raise_by(0.1F);
                }
                const bool held = rig.step();
                held_after_raise_s += held && second >= raised_s ? 1 : 0;
            }
            CHECK(held_after_raise_s == 0);
        }
        BurnerRig rig(algorithm);  // 20 s before: long enough for a burn of its own
        rig.cool_by(-0.04F);
        (void)rig.burn(200);
        rig.raise_by(0.1F);
        (void)rig.burn(20);
        CHECK(rig.run(60) == 31);
    }
}

TEST_CASE("F05 rule 6: after the PID was off it waits for its margin") {
    struct Case {
        std::uint8_t level;
        float lowest_c;
        float highest_c;
        float starts_at_c;  // the lower bound and M, at most half of the range
    };
    for (const Case& now : {Case{1, 37.0F, 60.0F, 38.0F}, Case{2, 37.0F, 60.0F, 39.0F}, Case{3, 37.0F, 60.0F, 40.0F},
                            Case{2, 10.0F, 80.0F, 12.0F}, Case{3, 51.0F, 56.0F, 53.5F}, Case{1, 51.0F, 56.0F, 52.0F}}) {
        CAPTURE(static_cast<int>(now.level));
        CAPTURE(now.starts_at_c);
        BurnerRig rig;
        rig.level = level_of(now.level);
        rig.pass.lowest_c = now.lowest_c;
        rig.pass.highest_c = now.highest_c;
        rig.earn_margin();
        rig.ask_for(now.starts_at_c - 0.1F);
        CHECK(rig.run(60) == 60);
        CHECK(rig.notes.starts_at_c == now.starts_at_c);
        rig.ask_for(now.starts_at_c);
        CHECK_FALSE(rig.step());
        CHECK(rig.notes.release == Release::EnoughDemand);
        rig.ask_for(now.starts_at_c - 0.9F);  // heat that is let through stays
        CHECK(rig.run(60) == 0);
    }
}

TEST_CASE("F05 rule 6: a room that is too cool ends the wait, and the other algorithms do not wait") {
    BurnerRig rig;
    rig.earn_margin();
    rig.ask_for(38.0F);
    CHECK(rig.step());
    rig.cool_by(0.16F);
    CHECK_FALSE(rig.step());
    CHECK(rig.notes.release == Release::RoomTooCool);
    for (const Algorithm algorithm : {Algorithm::Curve, Algorithm::ConstantFlow}) {
        BurnerRig other(algorithm);
        other.earn_margin();
        other.ask_for(37.1F);
        CHECK(other.run(60) == 0);
    }
}

TEST_CASE("F05: a rest of the PID turns into the wait for its margin") {
    BurnerRig rig;
    rig.begin_rest_with_margin();
    rig.ask_for(38.0F);
    CHECK(rig.run(25 * kMinuteS) == 25 * kMinuteS);  // well beyond the end of the rest
    CHECK_FALSE(rig.notes.resting);
    rig.ask_for(39.0F);
    CHECK_FALSE(rig.step());
}

TEST_CASE("F05: the lifting to CH min does not count for the margin, and nothing is held back without a request") {
    BurnerRig rig;
    rig.earn_margin();
    CHECK(rig.run(3600) == 0);
    rig.pass.wanted_c = 38.0F;
    rig.pass.flow_c = 45.0F;  // CH min 45
    CHECK(rig.step());
    rig.pass.wanted_c = 39.0F;
    CHECK_FALSE(rig.step());
}

TEST_CASE("F05 with the PID floor: a changed floor acts in the same pass, and a rest goes on") {
    BurnerRig waiting;
    waiting.earn_margin();
    waiting.ask_for(42.0F);
    waiting.pass.lowest_c = 41.0F;
    CHECK(waiting.run(60) == 60);
    waiting.pass.lowest_c = 40.0F;
    CHECK_FALSE(waiting.step());

    BurnerRig resting;
    resting.begin_rest();
    for (const float lowest_c : {45.0F, 10.0F, 55.0F}) {
        resting.pass.lowest_c = lowest_c;
        CHECK(resting.run(60) == 60);
        CHECK(resting.notes.resting);
    }
}

TEST_CASE("F05 with a schedule: a lower target ends neither a rest nor a wait") {
    BurnerRig resting(Algorithm::Curve);
    resting.begin_rest();
    resting.pass.target_c -= 0.05F;  // the room is still a little too cool
    CHECK(resting.run(60) == 60);
    BurnerRig waiting;
    waiting.earn_margin();
    waiting.ask_for(38.0F);
    (void)waiting.run(60);
    waiting.pass.target_c -= 0.05F;
    CHECK(waiting.run(60) == 60);
}

TEST_CASE("F05: a rest goes on unseen while the room is warm") {
    BurnerRig rig(Algorithm::Curve);
    rig.begin_rest();
    rig.ask_for_nothing();
    CHECK(rig.run(600) == 0);
    rig.ask_for(50.0F);
    CHECK(rig.run(1800) == 1500 - 630 - 1);
}

}  // namespace
