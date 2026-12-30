// F05, burner protection: how the length of a burn and who ended it set the rest and the margin that follow. Every
// expected value is worked out from docs/features/F05-burner-protection.md, "Rules" and "What happens to `f`"; e is how
// much too cool the room is.
#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <optional>

#include "burner_rig.h"

namespace {

using namespace ot3::control;
using namespace ot3::test;
using Release = ProtectionNotes::Release;

constexpr std::uint32_t kOverAfterMs = 30'000;

/// The control ends a burn of exactly so many milliseconds; heat is wanted again two seconds after the last flame.
void burn_exactly(BurnerRig& rig, std::uint32_t length_ms) {
    rig.ask_for(50.0F);
    rig.flame(true);
    (void)rig.step();
    for (std::uint32_t left_ms = length_ms; left_ms > 0;) {
        const std::uint32_t step_ms = left_ms > 1000 ? 1000 : left_ms;
        left_ms -= step_ms;
        if (left_ms == 0) {
            rig.ask_for_nothing();
        }
        (void)rig.step(step_ms);
    }
    rig.flame(false);
    (void)rig.run(1);
    rig.ask_for(50.0F);
    (void)rig.run(1);
}

/// Waits until the burn is over, 2 s after its last flame. The length of the rest from the last flame on, none if there
/// is no rest. Checks that heat comes back in exactly that millisecond.
std::optional<std::uint32_t> rest_after_burn(BurnerRig& rig) {
    CHECK(rig.run(27) == 0);  // until then the request is not taken away
    if (!rig.step()) {
        CHECK_FALSE(rig.notes.resting);
        return std::nullopt;
    }
    CHECK(rig.notes.resting);
    const std::uint32_t left_ms = rig.notes.rest_left_ms;
    std::uint32_t passed_ms = 0;
    for (; left_ms - passed_ms > 1000; passed_ms += 1000) {
        REQUIRE(rig.step());
    }
    if (left_ms - passed_ms > 1) {
        CHECK(rig.step(left_ms - passed_ms - 1));
    }
    CHECK_FALSE(rig.step(1));
    CHECK(rig.notes.release == Release::RestOver);
    return left_ms + kOverAfterMs;
}

TEST_CASE("F05 rule 2: the longer the burn, the shorter the rest, and none under 10 minutes") {
    struct Case {
        std::uint32_t burn_ms;
        std::uint32_t gentle_ms;  // 0 = no rest
        std::uint32_t balanced_ms;
        std::uint32_t few_starts_ms;
    };
    for (const Case& now :
         {Case{240'000, 1'200'000, 1'500'000, 2'400'000}, Case{300'000, 1'200'000, 1'500'000, 2'400'000},
          Case{600'000, 800'000, 1'000'000, 1'600'000}, Case{750'000, 600'000, 750'000, 1'200'000},
          Case{751'000, 0, 748'333, 1'197'333}, Case{840'000, 0, 600'000, 960'000}, Case{841'000, 0, 0, 957'333},
          Case{975'000, 0, 0, 600'000}, Case{976'000, 0, 0, 0}, Case{1'200'000, 0, 0, 0}, Case{3'600'000, 0, 0, 0}}) {
        CAPTURE(now.burn_ms);
        std::uint8_t number = 1;
        for (const std::uint32_t expected_ms : {now.gentle_ms, now.balanced_ms, now.few_starts_ms}) {
            CAPTURE(static_cast<int>(number));
            BurnerRig rig;
            rig.level = level_of(number++);
            burn_exactly(rig, now.burn_ms);
            CHECK(rest_after_burn(rig).value_or(0) == expected_ms);
        }
    }
}

TEST_CASE("F05 rule 2: the rest is whole milliseconds rounded down, worked out in 64 bits") {
    const auto rest_ms = [](std::uint8_t level, std::uint8_t rest_minutes, std::uint32_t burn_ms) {
        BurnerRig rig;
        rig.level = protection_level({.level = level, .rest_minutes = rest_minutes}).value();
        burn_exactly(rig, burn_ms);
        return rest_after_burn(rig).value_or(0);
    };
    for (const std::uint8_t level : {std::uint8_t{1}, std::uint8_t{2}, std::uint8_t{3}}) {
        CHECK(rest_ms(level, 45, 300'001) == 2'699'997);
        CHECK(rest_ms(level, 10, 300'000) == 600'000);
        CHECK(rest_ms(level, 10, 300'001) == 0);
    }
}

TEST_CASE("F05 rule 3: a changed setting acts at once on a rest that is running") {
    BurnerRig rig;
    burn_exactly(rig, 600'000);  // f = 2/3
    (void)rig.run(28 + 770);     // 800 s after the last flame
    CHECK(rig.held);
    rig.level = level_of(1);  // 800 s in all
    CHECK_FALSE(rig.step());
    CHECK(rig.notes.release == Release::RestOver);
}

/// The PID with these bounds, after a burn that was not hot water and whose rest is over; no heat is wanted.
float heat_starts_at(BurnerRig& rig) {
    rig.ask_for_nothing();
    (void)rig.run(80 * kMinuteS);
    const float starts_at_c = rig.notes.starts_at_c;
    if (starts_at_c > rig.pass.lowest_c) {
        rig.ask_for(starts_at_c - 0.1F);
        CHECK(rig.step());
        rig.ask_for_nothing();
        (void)rig.step();
    }
    rig.ask_for(starts_at_c);
    CHECK_FALSE(rig.step());
    return starts_at_c;
}

BurnerRig rig_with_bounds(float lowest_c, float highest_c, std::uint8_t level = 2) {
    BurnerRig rig;
    rig.level = level_of(level);
    rig.pass.lowest_c = lowest_c;
    rig.pass.highest_c = highest_c;
    return rig;
}

TEST_CASE("F05 rule 6: the longer the burn, the smaller the margin, at most half of the range") {
    struct Case {
        float highest_c;
        std::uint32_t burn_ms;
        std::uint8_t level;
        float starts_at_c;
    };
    for (const Case& now :
         {Case{60.0F, 240'000, 1, 31.0F}, Case{60.0F, 240'000, 2, 32.0F}, Case{60.0F, 240'000, 3, 33.0F},
          Case{60.0F, 750'000, 1, 30.5F}, Case{60.0F, 750'000, 2, 31.0F}, Case{60.0F, 750'000, 3, 31.5F},
          Case{60.0F, 1'200'000, 1, 30.0F}, Case{60.0F, 1'200'000, 2, 30.0F}, Case{60.0F, 1'200'000, 3, 30.0F},
          Case{35.0F, 240'000, 3, 32.5F}, Case{35.0F, 750'000, 3, 31.5F}}) {
        CAPTURE(now.highest_c);
        CAPTURE(now.burn_ms);
        CAPTURE(static_cast<int>(now.level));
        BurnerRig rig = rig_with_bounds(30.0F, now.highest_c, now.level);
        burn_exactly(rig, now.burn_ms);
        CHECK(heat_starts_at(rig) == now.starts_at_c);
    }
}

constexpr float kNoMarginC = 30.0F;  // the lower bound of the PID
constexpr float kWholeMarginC = 32.0F;

/// The boiler ends a burn of 4 minutes; heat stays wanted. Its rest is over afterwards.
void cut_out(BurnerRig& rig) {
    rig.ask_for(50.0F);
    (void)rig.burn(kShortBurnS);
    CHECK(rig.run(30) == 1);
    CHECK(rig.run(30 * kMinuteS) == 1470 - 1);  // the rest is whole
}

TEST_CASE("F05, who ended the burn: after a cut-out of the boiler no margin, but a whole rest") {
    BurnerRig rig = rig_with_bounds(30.0F, 60.0F);
    cut_out(rig);
    CHECK(heat_starts_at(rig) == kNoMarginC);
}

TEST_CASE("F05, who ended the burn: a cut-out counts for the whole stretch of wanted heat") {
    for (const float raise_k : {0.0F, 0.1F}) {  // a raised target does not begin a new stretch
        BurnerRig same = rig_with_bounds(30.0F, 60.0F);
        cut_out(same);
        same.raise_by(raise_k);
        burn_exactly(same, 240'000);
        CHECK(heat_starts_at(same) == kNoMarginC);
    }

    BurnerRig next = rig_with_bounds(30.0F, 60.0F);
    cut_out(next);
    next.ask_for_nothing();
    (void)next.step();  // one pass without wanted heat: a new stretch
    burn_exactly(next, 240'000);
    CHECK(heat_starts_at(next) == kWholeMarginC);

    BurnerRig waited = rig_with_bounds(30.0F, 60.0F);  // the second burn follows a rest that heat was wanted in
    cut_out(waited);
    burn_exactly(waited, 240'000);
    (void)rest_after_burn(waited);
    CHECK(waited.notes.starts_at_c == kNoMarginC);
}

TEST_CASE("F05, who ended the burn: a cut-out counts however short the burn was") {
    BurnerRig rig = rig_with_bounds(30.0F, 60.0F);
    (void)rig.burn(10);
    CHECK(rig.run(60) == 0);
    burn_exactly(rig, 240'000);
    CHECK(heat_starts_at(rig) == kNoMarginC);
}

TEST_CASE("F05, who ended the burn: it is read anew if the flame comes back within 30 s") {
    BurnerRig rig = rig_with_bounds(30.0F, 60.0F);
    (void)rig.burn(100);
    (void)rig.run(19);  // the flame is off for 20 s, while heat is wanted
    burn_exactly(rig, 120'000);
    CHECK(rest_after_burn(rig) == 1'500'000);  // one burn of 4 min
    CHECK(heat_starts_at(rig) == kWholeMarginC);

    BurnerRig longer = rig_with_bounds(30.0F, 60.0F);
    (void)longer.burn(610);
    (void)longer.run(19);
    burn_exactly(longer, 120'000);  // 750 s in all
    CHECK(rest_after_burn(longer) == 750'000);
    CHECK(heat_starts_at(longer) == 31.0F);
}

TEST_CASE("F05, who ended the burn: it is read in the first pass without a flame") {
    BurnerRig later = rig_with_bounds(30.0F, 60.0F);  // the control switches off only after the flame went out
    later.flame(true);
    (void)later.run(kShortBurnS + 1);
    later.flame(false);
    (void)later.step();
    CHECK(heat_starts_at(later) == kNoMarginC);

    BurnerRig together = rig_with_bounds(30.0F, 60.0F);  // both first seen in the same pass
    together.flame(true);
    (void)together.run(kShortBurnS + 1);
    together.flame(false);
    CHECK(heat_starts_at(together) == kNoMarginC);

    BurnerRig before = rig_with_bounds(30.0F, 60.0F);  // heat is wanted again before the burn is over
    before.burn_by_control(kShortBurnS);
    (void)before.step();
    before.ask_for(50.0F);
    CHECK(before.run(28) == 0);
    CHECK(before.step());
    CHECK(heat_starts_at(before) == kWholeMarginC);
}

TEST_CASE("F05, who ended the burn: hot water is nobody and leaves everything as it was") {
    for (const bool had_margin : {true, false}) {
        BurnerRig rig = rig_with_bounds(30.0F, 60.0F);
        if (had_margin) {
            rig.earn_margin();
        } else {
            burn_exactly(rig, 1'200'000);
            rig.ask_for_nothing();
        }
        (void)rig.run(60);
        rig.ask_for(50.0F);
        (void)rig.burn(kShortBurnS);
        rig.tap(true);
        (void)rig.run(60);
        rig.tap(false);
        CHECK(rig.run(kMinuteS) == 0);
        CHECK(heat_starts_at(rig) == (had_margin ? kWholeMarginC : kNoMarginC));
    }
}

TEST_CASE("F05, who ended the burn: unknown after a start and after stepping aside") {
    BurnerRig started = rig_with_bounds(30.0F, 60.0F);
    CHECK(heat_starts_at(started) == kNoMarginC);
    BurnerRig faulty = rig_with_bounds(30.0F, 60.0F);
    faulty.earn_margin();
    CHECK(faulty.notes.starts_at_c == kWholeMarginC);
    faulty.pass.conditions.boiler_fault = true;
    (void)faulty.step();
    faulty.pass.conditions.boiler_fault = false;
    CHECK(heat_starts_at(faulty) == kNoMarginC);
}

/// Seconds held back in the 45 minutes after the last flame.
int held_afterwards(BurnerRig& rig) {
    return rig.run(45 * kMinuteS);
}

TEST_CASE("F05, what happens to f: flames under 15 s and short burns after hot water leave it") {
    BurnerRig flash;  // f = 0 after 30 min; 10 s do not change that, 40 s do
    burn_exactly(flash, 1'800'000);
    CHECK(held_afterwards(flash) == 0);
    burn_exactly(flash, 10'000);
    CHECK(flash.notes.starts_at_c == flash.pass.lowest_c);
    CHECK(held_afterwards(flash) == 0);
    CHECK(heat_starts_at(flash) == 37.0F);
    burn_exactly(flash, 40'000);
    CHECK(held_afterwards(flash) == 1470);
    CHECK(heat_starts_at(flash) == 39.0F);

    struct Case {
        std::uint32_t burn_ms;
        float starts_at_c;
    };
    // Began 2 min after hot water; f was 0 before.
    for (const Case& now : {Case{360'000, 37.0F}, Case{599'000, 37.0F}, Case{600'000, 37.0F + (2.0F * 2.0F / 3.0F)}}) {
        CAPTURE(now.burn_ms);
        BurnerRig tapped;
        burn_exactly(tapped, 1'800'000);
        (void)held_afterwards(tapped);
        tapped.tap(true);
        (void)tapped.run(20);
        tapped.tap(false);
        (void)tapped.run(2 * kMinuteS);
        burn_exactly(tapped, now.burn_ms);
        CHECK((held_afterwards(tapped) > 0) == (now.burn_ms >= 600'000));
        CHECK(std::abs(heat_starts_at(tapped) - now.starts_at_c) < 0.001F);
    }
}

TEST_CASE("F05, what happens to f: a long burn after hot water, and one that hot water ends") {
    BurnerRig longer;
    longer.earn_margin();
    longer.tap(true);
    (void)longer.run(20);
    longer.tap(false);
    (void)longer.run(2 * kMinuteS);
    burn_exactly(longer, 1'500'000);
    CHECK(held_afterwards(longer) == 0);
    CHECK(heat_starts_at(longer) == 37.0F);
}

TEST_CASE("F05, what happens to f: raised in a burn that began soon after hot water, which stays such a burn") {
    BurnerRig rig;
    rig.tap(true);
    (void)rig.run(20);
    rig.tap(false);
    (void)rig.run(8 * kMinuteS);
    rig.ask_for(50.0F);
    rig.flame(true);
    (void)rig.run(3 * kMinuteS);  // hot water was 11 min ago when the target is raised
    rig.raise_by(0.5F);
    (void)rig.run(2);
    rig.cool_by(0.0F);
    burn_exactly(rig, 4U * kMinuteS * 1000);
    CHECK(held_afterwards(rig) == 0);
    CHECK(heat_starts_at(rig) == 37.0F);
}

TEST_CASE("F05, what happens to f: a raised target takes the rest away but does not shorten the burn") {
    struct Case {
        int burn_s;
        int raised_s;  // from the last flame
        int held_s;    // afterwards
        float starts_at_c;
    };
    for (const Case& now : {Case{1800, -900, 0, 37.0F}, Case{1800, -20, 0, 37.0F}, Case{1800, -5, 0, 37.0F},
                            Case{1800, 10, 0, 37.0F}, Case{240, -120, 1470, 39.0F}, Case{240, -20, 1470, 39.0F},
                            Case{240, -10, 0, 39.0F}, Case{240, 10, 0, 39.0F}}) {
        CAPTURE(now.burn_s);
        CAPTURE(now.raised_s);
        BurnerRig rig;
        int held_s = 0;
        for (int second = -now.burn_s; second < 45 * kMinuteS; ++second) {
            rig.flame(second <= 0);
            // The control ends the burn; it wants heat again from the raise or from 2 s later on.
            if (second == 0) {
                rig.ask_for_nothing();
            }
            if (second == 2) {
                rig.ask_for(50.0F);
            }
            if (second == now.raised_s) {
                rig.raise_by(0.5F);
            } else if (second == now.raised_s + 2) {
                rig.cool_by(0.0F);  // warm enough again
            }
            held_s += rig.step() ? 1 : 0;
        }
        CHECK(held_s == now.held_s);
        CHECK(heat_starts_at(rig) == now.starts_at_c);
    }
}

TEST_CASE("F05, what happens to f: a flame that burns already when it begins counts from then on") {
    for (const bool was_faulty : {false, true}) {
        BurnerRig rig;
        rig.flame(true);
        rig.pass.conditions.boiler_fault = was_faulty;
        rig.is_on = was_faulty;
        (void)rig.run(30 * kMinuteS);
        rig.pass.conditions.boiler_fault = false;
        rig.is_on = true;
        (void)rig.burn(3 * kMinuteS);
        CHECK(held_afterwards(rig) == 1470);  // up to one rest too many, accepted
    }
}

TEST_CASE("F05, what happens to f: a rest that ends early leaves it, and it never runs twice") {
    BurnerRig cool;
    cool.begin_rest_with_margin();
    cool.cool_by(0.16F);
    CHECK_FALSE(cool.step());
    cool.cool_by(0.0F);
    CHECK(held_afterwards(cool) == 0);
    CHECK(heat_starts_at(cool) == 39.0F);
}

}  // namespace
