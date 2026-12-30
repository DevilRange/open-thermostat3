// F05, burner protection: hot water, boilers that report less, and the wrap of the clock. Every expected value is from
// docs/features/F05-burner-protection.md.
#include <doctest/doctest.h>

#include <cstdint>

#include "burner_rig.h"

namespace {

using namespace ot3::control;
using namespace ot3::test;

TEST_CASE("F05 hot water: a tap during a burn, no rest") {
    BurnerRig rig(Algorithm::Curve);
    (void)rig.burn(kShortBurnS);
    rig.tap(true);
    CHECK(rig.run(2) == 0);
    rig.tap(false);
    CHECK(rig.run(600) == 0);
    BurnerRig late(Algorithm::Curve);  // the flame goes off up to 30 s before the bit
    (void)late.burn(kShortBurnS);
    CHECK(late.run(29) == 0);
    late.tap(true);
    CHECK(late.run(5) == 0);
    late.tap(false);
    CHECK(late.run(600) == 0);
}

TEST_CASE("F05 hot water: short burns in the 10 minutes after it bring no rest, later ones do") {
    struct Case {
        int after_s;  // from the last pass with hot water to the first flame
        int burn_s;
        bool rests;
    };
    for (const Case& now : {Case{60, 120, false}, Case{599, 599, false}, Case{599, 600, true}, Case{601, 120, true}}) {
        CAPTURE(now.after_s);
        CAPTURE(now.burn_s);
        BurnerRig rig(Algorithm::Curve);
        rig.pass.boiler = {.flame = true, .ch_active = false, .dhw_active = true};
        (void)rig.run(60);
        rig.flame(false);
        (void)rig.run(now.after_s - 1);
        (void)rig.burn(now.burn_s);
        CHECK((rig.run(60) > 0) == now.rests);
    }
}

TEST_CASE("F05 hot water: a tap during a rest changes nothing about the rest") {
    BurnerRig rig(Algorithm::Curve);
    rig.begin_rest();
    rig.pass.boiler = {.flame = true, .ch_active = true, .dhw_active = true};
    CHECK(rig.run(300) == 300);
    rig.flame(false);
    CHECK(rig.run(1800) == 1500 - 330 - 1);
}

TEST_CASE("F05, boilers that report less: neither a rest nor a wait for the margin") {
    for (const bool has_flame : {true, false}) {
        BurnerRig rig;
        rig.pass.boiler = {.flame = has_flame, .ch_active = !has_flame, .dhw_active = false};
        CHECK(rig.run(3000) == 0);
        rig.ask_for_nothing();
        (void)rig.run(60);
        rig.ask_for(37.1F);
        CHECK(rig.run(3000) == 0);
    }
    BurnerRig stuck;  // a flame that never goes off
    stuck.flame(true);
    (void)stuck.run(3000);
    stuck.ask_for_nothing();
    (void)stuck.run(29);
    stuck.ask_for(50.0F);
    CHECK(stuck.run(3000) == 0);
}

TEST_CASE("F05: the wrap of the millisecond counter changes nothing") {
    constexpr std::uint32_t kWrapMs = 0U - 1'000'000U;  // the counter wraps 1000 s after this start
    for (const int lead_s : {0, 300, 600, 900, 990, 1000, 1100}) {
        CAPTURE(lead_s);
        int held_s = 0;
        BurnerRig early(Algorithm::Pid, 1000);
        BurnerRig wrapped(Algorithm::Pid, kWrapMs + static_cast<std::uint32_t>(lead_s) * 1000);
        for (int second = 0; second < 14'400; ++second) {
            for (BurnerRig* const rig : {&early, &wrapped}) {
                rig->flame(second % 2400 < 300);
                rig->ask_for(second % 2400 < 1900 ? 50.0F : 38.0F);
                rig->tap(second % 2400 >= 600 && second % 2400 < 620);
                rig->cool_by(second % 2400 > 2300 ? 0.26F : 0.0F);  // too cool some minutes after each rest
                if (second % 2400 >= 299 && second % 2400 < 360) {
                    rig->ask_for_nothing();  // the control ends the burn
                }
            }
            const bool held = early.step();
            REQUIRE(held == wrapped.step());
            REQUIRE(early.notes.aside == wrapped.notes.aside);
            held_s += held ? 1 : 0;
        }
        CHECK(held_s > 1000);
        CHECK(early.notes.aside == AsideCase::RoomCoolsTooFast);  // twice too cool: the rest of the day
    }
}

TEST_CASE("F05: no mark comes alive again after 49.7 days") {
    BurnerRig rig(Algorithm::Curve);
    rig.begin_rest();
    rig.ask_for_nothing();
    (void)rig.run(3600);
    // Passes of 10 s, the longest that are no time jump, until the counter shows the time of the rest again.
    for (std::uint32_t span = 0; span < 429'496; ++span) {
        CHECK_FALSE(rig.step(10'000));
    }
    rig.ask_for(50.0F);
    CHECK(rig.run(30) == 0);
}

TEST_CASE("F05: a flame that is on for longer than the counter runs is still a long burn") {
    BurnerRig rig(Algorithm::Curve);
    rig.flame(true);
    // Passes of 10 s for 49.7 days, and 4 min more, so that the counter shows a short burn.
    for (std::uint32_t span = 0; span < 429'496 + 24; ++span) {
        (void)rig.step(10'000);
    }
    rig.flame(false);
    CHECK(rig.run(60 * kMinuteS) == 0);
}

}  // namespace
