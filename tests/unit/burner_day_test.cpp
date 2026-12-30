// F05, burner protection: the burns and pauses of the last 24 hours and the hints. Every expected value is from
// docs/features/F05-burner-protection.md, "When it acts, how long and why".
#include <doctest/doctest.h>

#include <cstdint>

#include "burner_rig.h"

namespace {

using namespace ot3::control;
using namespace ot3::test;

constexpr int kHourS = 60 * kMinuteS;

/// Switched off, so that every burn is let through: burns are counted then too.
BurnerRig only_counting(Algorithm algorithm = Algorithm::Curve) {
    BurnerRig rig(algorithm);
    rig.is_on = false;
    (void)rig.step();  // a burn needs a request in the pass before
    return rig;
}

/// The counts once the running hour has joined them.
BurnerDay day_after_an_hour(BurnerRig& rig) {
    (void)rig.run(kHourS);
    return rig.diary.report().day;
}

void pause_of_a_minute(BurnerRig& rig) {
    rig.cool_by(0.1F);
    rig.ask_for_nothing();
    (void)rig.run(130);
    rig.ask_for(38.0F);
    (void)rig.run(60);
}

TEST_CASE("F05 day: hours fill one by one, and the running one is not in them") {
    BurnerRig rig = only_counting();
    (void)rig.burn(600);
    (void)rig.run(60);
    CHECK(rig.diary.report().day.hours == 0);
    CHECK(rig.diary.report().day.heating_starts == 0);
    (void)rig.run(kHourS);
    CHECK(rig.diary.report().day.hours == 1);
    CHECK(rig.diary.report().day.heating_starts == 1);
    CHECK(rig.diary.report().day.burn_average_minutes == 10);
    (void)rig.run(23 * kHourS);
    CHECK(rig.diary.report().day.hours == 24);
    CHECK(rig.diary.report().day.heating_starts == 1);
    (void)rig.run(kHourS);
    CHECK(rig.diary.report().day.hours == 24);
    CHECK(rig.diary.report().day.heating_starts == 0);
    CHECK(rig.diary.report().day.burn_average_minutes == 0);
}

TEST_CASE("F05 day: a burn belongs to the hour in which it ends, with its whole length") {
    BurnerRig rig = only_counting();
    (void)rig.run(3000);
    (void)rig.burn(5 * kHourS);
    CHECK(rig.diary.report().day.hours == 5);
    CHECK(rig.diary.report().day.heating_starts == 0);
    const BurnerDay day = day_after_an_hour(rig);
    CHECK(day.heating_starts == 1);
    CHECK(day.burn_average_minutes == 300);
}

TEST_CASE("F05 day: a burn counts from 15 s on, flames less than 30 s apart are one") {
    BurnerRig rig = only_counting();
    (void)rig.burn(14);
    (void)rig.run(100);
    CHECK(day_after_an_hour(rig).heating_starts == 0);
    (void)rig.burn(15);
    (void)rig.run(100);
    CHECK(day_after_an_hour(rig).heating_starts == 1);
    CHECK(rig.diary.report().day.burn_average_minutes == 0);
    for (int flicker = 0; flicker < 10; ++flicker) {
        (void)rig.burn(60);
        (void)rig.run(28);
    }
    (void)rig.run(100);
    (void)rig.burn(120);
    (void)rig.run(30);  // the last flame was 31 s ago when the next one shows
    (void)rig.burn(120);
    (void)rig.run(100);
    CHECK(day_after_an_hour(rig).heating_starts == 4);
    // 15 s, 10 x 60 s and 9 x 29 s, and twice 120 s: 1116 s in 4 burns, 4 min 39 s.
    CHECK(rig.diary.report().day.burn_average_minutes == 4);
}

TEST_CASE("F05 day: hot water ends a burn, and burns that begin within 10 minutes after it do not count") {
    BurnerRig rig = only_counting();
    (void)rig.burn(300);
    rig.flame(true);
    rig.tap(true);
    (void)rig.run(10);
    rig.flame(true);  // still heating after the tap: a new burn, but it began after hot water
    (void)rig.run(1200);
    rig.flame(false);
    (void)rig.run(100);
    BurnerDay day = day_after_an_hour(rig);
    CHECK(day.heating_starts == 1);
    CHECK(day.burn_average_minutes == 5);

    rig.pass.boiler = {.flame = true, .ch_active = false, .dhw_active = true};
    (void)rig.run(60);
    rig.flame(false);
    (void)rig.run(600);
    (void)rig.burn(300);
    (void)rig.run(100);
    day = day_after_an_hour(rig);
    CHECK(day.heating_starts == 2);
}

TEST_CASE("F05 day: neither stepping aside nor a raised target cuts a burn in two") {
    BurnerRig rig;
    (void)rig.burn(300);
    rig.pass.conditions.boiler_fault = true;
    (void)rig.burn(300);
    rig.pass.conditions.boiler_fault = false;
    rig.raise_by(0.1F);
    (void)rig.burn(300);
    (void)rig.run(40);
    CHECK(rig.diary.report().phase == BurnerPhase::Ready);
    const BurnerDay day = day_after_an_hour(rig);
    CHECK(day.heating_starts == 1);
    CHECK(day.burn_average_minutes == 15);  // 902 s
}

TEST_CASE("F05 day: a burn needs a flame, `ch_active` and a request in the pass before") {
    BurnerRig rig = only_counting();
    rig.pass.boiler = {.flame = true, .ch_active = false, .dhw_active = false};
    (void)rig.run(600);
    rig.pass.boiler = {.flame = false, .ch_active = true, .dhw_active = false};
    (void)rig.run(600);
    rig.ask_for_nothing();
    (void)rig.run(2);
    (void)rig.burn(600);
    (void)rig.run(100);
    CHECK(day_after_an_hour(rig).heating_starts == 0);
}

TEST_CASE("F05 day: pauses and their minutes, to the nearest and at least 1") {
    struct Case {
        int held_s;
        int minutes;
    };
    for (const Case& now : {Case{31, 1}, Case{89, 1}, Case{91, 2}, Case{1000, 17}}) {
        CAPTURE(now.held_s);
        BurnerRig rig;
        rig.earn_margin();
        rig.ask_for(38.0F);
        CHECK(rig.run(now.held_s) == now.held_s);
        rig.ask_for(50.0F);
        const BurnerDay day = day_after_an_hour(rig);
        CHECK(day.pauses == 1);
        CHECK(day.paused_minutes == now.minutes);
    }
    BurnerRig rig;
    rig.earn_margin();
    for (int number = 0; number < 5; ++number) {  // 5 x 40 s: the sum is rounded, not each one
        rig.ask_for_nothing();
        (void)rig.run(5);
        rig.ask_for(38.0F);
        (void)rig.run(40);
        rig.ask_for(50.0F);
        (void)rig.run(5);
    }
    const BurnerDay day = day_after_an_hour(rig);
    CHECK(day.pauses == 5);
    CHECK(day.paused_minutes == 3);
}

TEST_CASE("F05 hints: a target that is raised very often") {
    struct Case {
        int raised;  // so many pauses end by a raised target
        int cool;    // and so many because the room is too cool: that alone is no hint
        BurnerHint hint;
    };
    for (const Case& now :
         {Case{6, 0, BurnerHint::TargetRaisedOften}, Case{5, 0, BurnerHint::None},
          Case{4, 3, BurnerHint::TargetRaisedOften}, Case{3, 3, BurnerHint::None}, Case{0, 8, BurnerHint::None}}) {
        CAPTURE(now.raised);
        CAPTURE(now.cool);
        BurnerRig rig;
        rig.earn_margin();  // so that the boiler has reported a flame too
        for (int number = 0; number < now.raised + now.cool; ++number) {
            pause_of_a_minute(rig);
            CHECK(rig.held);
            if (number == 0) {
                rig.pass.boiler = {.flame = true, .ch_active = false, .dhw_active = true};  // hot water changes nothing
                (void)rig.run(5);
                rig.pass.boiler = {};
            }
            if (number < now.raised) {
                rig.raise_by(0.1F);
            } else {
                rig.cool_by(0.35F);
                rig.ask_for(60.0F);
            }
            CHECK_FALSE(rig.step());
        }
        CHECK(rig.diary.report().hint == BurnerHint::None);  // the running hour does not count yet
        (void)rig.run(kHourS);
        CHECK(rig.diary.report().day.pauses == now.raised + now.cool);
        CHECK(rig.diary.report().hint == now.hint);
        CHECK(rig.diary.report().cap_c == 0);
    }
}

TEST_CASE("F05 hints: a boiler that never reports its flame") {
    struct Case {
        bool flame;
        bool ch_active;
        BurnerHint hint;
    };
    for (const Case& now :
         {Case{false, false, BurnerHint::NoFlameReported}, Case{true, false, BurnerHint::NoFlameReported},
          Case{false, true, BurnerHint::NoFlameReported}, Case{true, true, BurnerHint::None}}) {
        BurnerRig rig(Algorithm::Curve);
        rig.pass.boiler = {.flame = now.flame, .ch_active = now.ch_active, .dhw_active = false};
        (void)rig.run(20);
        rig.pass.boiler = {};
        rig.ask_for_nothing();  // only the time with a request counts
        (void)rig.run(3 * kHourS);
        CHECK(rig.diary.report().hint == BurnerHint::None);
        rig.ask_for(50.0F);
        (void)rig.run(kHourS);
        CHECK(rig.diary.report().hint == BurnerHint::None);
        (void)rig.run(kHourS);
        CHECK(rig.diary.report().hint == now.hint);
    }
}

}  // namespace
