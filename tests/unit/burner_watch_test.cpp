// F05, burner protection: a room that cools too fast, and the day in which heating is left alone then. Every expected
// value is from docs/features/F05-burner-protection.md, "A room that cools too fast".
#include <doctest/doctest.h>

#include <cstdint>
#include <functional>
#include <limits>
#include <utility>

#include "burner_rig.h"

namespace {

using namespace ot3::control;
using namespace ot3::test;
using Release = ProtectionNotes::Release;

constexpr std::uint32_t kDayMs = 24U * 60 * 60 * 1000;
constexpr int kDayS = 24 * 60 * kMinuteS;

/// A whole rest that ends by time, with a room that is warm enough.
void rest_until_over(BurnerRig& rig) {
    rig.cool_by(0.0F);
    rig.begin_rest();
    CHECK(rig.held);
    while (rig.step()) {
    }
    REQUIRE(rig.notes.release == Release::RestOver);
}

/// Passes from the end of a rest on: warm enough for so many seconds, then one pass so much too cool.
void cools_after(BurnerRig& rig, int seconds, float too_cool_k = 0.26F) {
    (void)rig.run(seconds - 1);
    rig.cool_by(too_cool_k);
    CHECK_FALSE(rig.step());
}

/// One bad watch: it stays in mind.
void one_bad_rest(BurnerRig& rig) {
    rest_until_over(rig);
    cools_after(rig, 10 * kMinuteS);
    CHECK(rig.notes.aside == AsideCase::None);
    rig.cool_by(0.0F);
}

/// True if the next bad watch is the second one in a row.
bool had_one_bad(BurnerRig& rig) {
    rest_until_over(rig);
    cools_after(rig, 10 * kMinuteS);
    return rig.notes.aside == AsideCase::RoomCoolsTooFast;
}

/// The day aside begins in this pass.
void begin_day(BurnerRig& rig) {
    one_bad_rest(rig);
    REQUIRE(had_one_bad(rig));
    rig.cool_by(0.0F);
}

TEST_CASE("F05 watch: too cool after two rests in a row, and it leaves heating alone") {
    BurnerRig rig;
    one_bad_rest(rig);
    rest_until_over(rig);
    cools_after(rig, 10 * kMinuteS);
    CHECK(rig.notes.aside == AsideCase::RoomCoolsTooFast);
    rig.cool_by(0.0F);
    rig.begin_rest();
    CHECK_FALSE(rig.held);
    CHECK(rig.notes.aside == AsideCase::RoomCoolsTooFast);
}

TEST_CASE("F05 watch: it looks for 30 minutes from the end of the rest") {
    for (const auto& [seconds, is_bad] : {std::pair{1, true}, {1799, true}, {1800, true}, {1801, false}}) {
        CAPTURE(seconds);
        BurnerRig rig;
        one_bad_rest(rig);
        rest_until_over(rig);
        cools_after(rig, seconds);
        CHECK((rig.notes.aside == AsideCase::RoomCoolsTooFast) == is_bad);
        if (!is_bad) {
            CHECK_FALSE(had_one_bad(rig));  // a good one in between: it counts from the beginning again
        }
    }
}

TEST_CASE("F05 watch: the threshold is 0.1 K beyond the comfort limit, at least 0.25 K") {
    struct Case {
        float limit_k;  // `bpLimit`
        float bad_k;
    };
    for (const Case& now : {Case{0.0F, 0.25F}, Case{0.1F, 0.25F}, Case{0.2F, 0.30F}, Case{0.5F, 0.60F}}) {
        for (const float more_k : {-0.01F, 0.01F}) {
            CAPTURE(now.limit_k);
            CAPTURE(more_k);
            BurnerRig rig;
            rig.level = protection_level({.level = 2, .limit_k = now.limit_k}).value();
            for (int number = 0; number < 2; ++number) {
                rest_until_over(rig);
                cools_after(rig, 10 * kMinuteS, now.bad_k + more_k);
            }
            CHECK((rig.notes.aside == AsideCase::RoomCoolsTooFast) == (more_k > 0.0F));
        }
    }
}

TEST_CASE("F05 watch: also after a rest that the room ended, and while no heat is wanted") {
    BurnerRig rig;
    for (int number = 0; number < 2; ++number) {
        rig.cool_by(0.0F);
        rig.begin_rest();
        rig.cool_by(0.16F);
        CHECK_FALSE(rig.step());
        CHECK(rig.notes.release == Release::RoomTooCool);
        cools_after(rig, 5);
    }
    CHECK(rig.notes.aside == AsideCase::RoomCoolsTooFast);

    BurnerRig warm;  // the rest runs out unseen
    for (int number = 0; number < 2; ++number) {
        warm.cool_by(0.0F);
        warm.ask_for(50.0F);
        warm.begin_rest();
        warm.ask_for_nothing();
        (void)warm.run(25 * kMinuteS);
        cools_after(warm, 5);
    }
    CHECK(warm.notes.aside == AsideCase::RoomCoolsTooFast);
}

TEST_CASE("F05 watch: the wait for the margin after a rest is watched, but not one without a rest") {
    BurnerRig rig;
    for (int number = 0; number < 2; ++number) {
        rig.cool_by(0.0F);
        rig.begin_rest_with_margin();
        rig.ask_for(38.0F);
        (void)rig.run(25 * kMinuteS);
        CHECK(rig.held);
        cools_after(rig, 60);
    }
    CHECK(rig.notes.aside == AsideCase::RoomCoolsTooFast);

    BurnerRig waiting;
    waiting.earn_margin();
    for (int number = 0; number < 5; ++number) {
        waiting.cool_by(0.0F);
        waiting.ask_for_nothing();
        (void)waiting.run(60);
        waiting.ask_for(38.0F);
        CHECK(waiting.run(60) == 60);
        cools_after(waiting, 1);
        CHECK(waiting.notes.aside == AsideCase::None);
    }
}

TEST_CASE("F05 watch: a next rest that is not bad forgets the one before") {
    BurnerRig rig;
    one_bad_rest(rig);
    rest_until_over(rig);
    CHECK(rig.run(30 * kMinuteS) == 0);
    CHECK_FALSE(had_one_bad(rig));
    CHECK(had_one_bad(rig));  // that one counts again

    BurnerRig quick;  // the next rest begins before the 30 minutes are over
    one_bad_rest(quick);
    rest_until_over(quick);
    quick.begin_rest();
    REQUIRE(quick.held);
    quick.raise_by(0.5F);  // ends it without a watch of its own
    CHECK_FALSE(quick.step());
    CHECK_FALSE(had_one_bad(quick));
}

TEST_CASE("F05 watch: without a verdict the one before stays in mind") {
    using Change = std::function<void(BurnerRig&)>;
    const Change changes[] = {
        [](BurnerRig& rig) { rig.raise_by(0.5F); },
        [](BurnerRig& rig) { rig.raise_by(-0.1F); },
        [](BurnerRig& rig) { rig.tap(true); },
        [](BurnerRig& rig) { rig.pass.conditions.boiler_fault = true; },
        [](BurnerRig& rig) { rig.pass.now_ms += 10'000; },
    };
    for (const Change& change : changes) {
        BurnerRig rig;
        one_bad_rest(rig);
        rest_until_over(rig);
        rig.cool_by(0.26F);  // in the same pass as the change: no verdict comes first
        change(rig);
        CHECK_FALSE(rig.step());
        CHECK(rig.notes.aside != AsideCase::RoomCoolsTooFast);
        rig.tap(false);
        rig.pass.conditions.boiler_fault = false;
        rig.cool_by(0.4F);
        (void)rig.run(60);
        CHECK(rig.notes.aside == AsideCase::None);  // it does not look any more
        rig.cool_by(0.0F);
        (void)rig.run(20 * kMinuteS);
        CHECK(had_one_bad(rig));
    }
}

TEST_CASE("F05 watch: none after a rest that a raised target ended") {
    BurnerRig rig;
    one_bad_rest(rig);
    rig.begin_rest();
    rig.raise_by(0.5F);  // more than the comfort limit in the same pass: the raise counts
    CHECK_FALSE(rig.step());
    CHECK(rig.notes.release == Release::TargetRaised);
    rig.cool_by(0.4F);
    CHECK(rig.run(60) == 0);
    CHECK(rig.notes.aside == AsideCase::None);
    CHECK(had_one_bad(rig));
}

TEST_CASE("F05 day aside: 24 hours by the clock, whatever else happens, then heat goes through first") {
    BurnerRig rig;
    begin_day(rig);
    int held_s = 0;
    for (int second = 1; second < kDayS; ++second) {
        rig.flame(second % 1200 < 240);
        rig.tap(second % 5000 < 100);
        if (second % 7000 == 0) {
            rig.raise_by(second % 14'000 == 0 ? 0.5F : -0.5F);
        }
        rig.level = level_of(static_cast<std::uint8_t>(1 + (second / 20'000 % 3)));
        held_s += rig.step() ? 1 : 0;
        REQUIRE(rig.notes.aside == AsideCase::RoomCoolsTooFast);
    }
    CHECK(held_s == 0);
    rig.pass.boiler = {};
    rig.ask_for(37.0F);
    CHECK_FALSE(rig.step());
    CHECK(rig.notes.aside == AsideCase::None);
    CHECK(rig.run(3600) == 0);
    rig.ask_for(50.0F);
    CHECK_FALSE(had_one_bad(rig));  // `bad` began at 0
}

TEST_CASE("F05 day aside: other reasons have their word, and the day runs on") {
    BurnerRig rig;
    begin_day(rig);
    (void)rig.run(3600);
    rig.pass.conditions.boiler_fault = true;
    (void)rig.run(300);
    CHECK(rig.notes.aside == AsideCase::BoilerFault);
    rig.pass.conditions.boiler_fault = false;
    (void)rig.step();
    CHECK(rig.notes.aside == AsideCase::RoomCoolsTooFast);
    (void)rig.run(kDayS - 3902);
    CHECK(rig.notes.aside == AsideCase::RoomCoolsTooFast);
    (void)rig.step();
    CHECK(rig.notes.aside == AsideCase::None);
}

TEST_CASE("F05 day aside: only switching off ends it early, and that forgets everything") {
    BurnerRig rig;
    begin_day(rig);
    rig.is_on = false;
    (void)rig.step();
    rig.is_on = true;
    (void)rig.step();
    CHECK(rig.notes.aside == AsideCase::None);
    CHECK_FALSE(had_one_bad(rig));
    rig.is_on = false;
    (void)rig.step();
    rig.is_on = true;
    CHECK_FALSE(had_one_bad(rig));
}

TEST_CASE("F05 day aside: the wrap of the clock and a clock that jumps do not make it longer") {
    // The counter wraps in the middle of the day.
    BurnerRig wrapped(Algorithm::Pid, 0U - (kDayMs / 2));
    begin_day(wrapped);
    (void)wrapped.run(kDayS - 1);
    CHECK(wrapped.notes.aside == AsideCase::RoomCoolsTooFast);
    (void)wrapped.step();
    CHECK(wrapped.notes.aside == AsideCase::None);
    // Set back by a second, or far ahead: 49.7 days less a second have passed, or 25 h. The day is over.
    for (const std::uint32_t jump_ms : {std::numeric_limits<std::uint32_t>::max() - 999U, kDayMs + 3'600'000U}) {
        BurnerRig jumped;
        begin_day(jumped);
        (void)jumped.step(jump_ms);
        CHECK(jumped.notes.aside == AsideCase::TimeJump);
        (void)jumped.step();
        CHECK(jumped.notes.aside == AsideCase::None);
    }
}

TEST_CASE("F05 day aside: what the report says") {
    BurnerRig rig;
    one_bad_rest(rig);
    CHECK(rig.diary.report().aside_until_s == 0);
    REQUIRE(had_one_bad(rig));
    BurnerReport report = rig.diary.report();
    const std::uint32_t begin_s = report.now_s;
    CHECK(report.phase == BurnerPhase::SteppedAside);
    CHECK(report.aside == AsideCase::RoomCoolsTooFast);
    CHECK(report.since_s == begin_s);
    CHECK(report.aside_until_s == begin_s + 86'400);
    rig.pass.conditions.boiler_fault = true;
    (void)rig.run(300);
    CHECK(rig.diary.report().aside_until_s == 0);  // only with its own reason
    rig.pass.conditions.boiler_fault = false;
    (void)rig.step(700);
    (void)rig.run(5000);
    report = rig.diary.report();
    CHECK(report.since_s == begin_s);
    CHECK(report.aside_until_s == begin_s + 86'400);

    // In the middle of a wait for the margin: the pause ends with that word.
    BurnerRig waiting;
    one_bad_rest(waiting);
    waiting.begin_rest_with_margin();
    waiting.ask_for(38.0F);
    (void)waiting.run(25 * kMinuteS);
    REQUIRE(waiting.held);
    cools_after(waiting, 60);
    CHECK(waiting.diary.report().pauses[0].end == PauseEnd::SteppedAside);
    CHECK(waiting.diary.report().pauses[0].aside == AsideCase::RoomCoolsTooFast);
}

}  // namespace
