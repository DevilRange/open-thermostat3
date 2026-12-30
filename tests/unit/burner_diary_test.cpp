// F05, burner protection: the pause that is shown, its reason, its time and its end. Every expected value is from
// docs/features/F05-burner-protection.md, "When it acts, how long and why".
#include <doctest/doctest.h>

#include <cstdint>

#include "burner_rig.h"

namespace {

using namespace ot3::control;
using namespace ot3::test;

/// The PID asks for less than its margin after it was off: heat is held back from the next pass on. Only once the
/// margin applies, see BurnerRig::earn_margin().
void begin_wait(BurnerRig& rig) {
    rig.ask_for_nothing();
    (void)rig.run(5);
    rig.ask_for(38.0F);
}

PauseRecord last_pause(const BurnerRig& rig) {
    const BurnerReport report = rig.diary.report();
    REQUIRE_FALSE(last_pauses(report).empty());
    return report.pauses[0];
}

TEST_CASE("F05 report: a rest after a burn of 4 minutes") {
    BurnerRig rig;
    (void)rig.burn(kShortBurnS + 20);
    CHECK(rig.run(29) == 0);
    CHECK(rig.run(30) == 30);
    CHECK(rig.diary.report().phase == BurnerPhase::Ready);  // not longer than 30 s yet
    (void)rig.step();
    const BurnerReport report = rig.diary.report();
    CHECK(report.is_on);
    CHECK(report.phase == BurnerPhase::Resting);
    CHECK(report.aside == AsideCase::None);
    CHECK(report.pause.reason == PauseReason::LastBurn);
    CHECK(report.pause.burn_minutes == 4);
    CHECK(report.pause.burn_ended_by == BurnEnd::Boiler);
    CHECK(report.since_s == report.now_s - 30);  // the first pass that held back
    // 25 min from the last flame, 30 s before that pass.
    CHECK(report.pause.until_is == PauseUntil::EndOfRest);
    CHECK(report.pause.until_s == report.since_s + 1470);
    CHECK(report.pause.rest_until_s == report.pause.until_s);
    CHECK(minutes_left(report) == 24);
    CHECK(report.pause.asks_tenths_c == 500);
    CHECK(report.pause.starts_at_tenths_c == 370);   // the boiler ended the burn: no margin
    CHECK(report.pause.room_limit_tenths_c == 208);  // 20.85
    CHECK(last_pauses(report).empty());

    while (rig.step()) {
        CHECK(rig.diary.report().pause.until_s == report.pause.until_s);
    }
    const BurnerReport after = rig.diary.report();
    CHECK(after.now_s == report.pause.until_s);
    CHECK(after.phase == BurnerPhase::Ready);
    REQUIRE(last_pauses(after).size() == 1);
    const PauseRecord& pause = after.pauses[0];
    CHECK(pause.start_s == report.since_s);
    CHECK(pause.held_minutes == 25);
    CHECK(pause.reason == PauseReason::LastBurn);
    CHECK(pause.burn_minutes == 4);
    CHECK(pause.burn_ended_by == BurnEnd::Boiler);
    CHECK(pause.end == PauseEnd::RestOver);
    CHECK(pause.aside == AsideCase::None);
}

TEST_CASE("F05 report: who ended the burn, and a burn of less than a minute") {
    BurnerRig rig(Algorithm::Curve);
    rig.flame(true);
    (void)rig.run(50);
    rig.ask_for_nothing();
    (void)rig.run(3);  // the flame goes out some seconds after the request
    rig.flame(false);
    (void)rig.run(30);
    rig.ask_for(50.0F);
    CHECK(rig.run(40) == 40);
    const BurnerReport report = rig.diary.report();
    CHECK(report.phase == BurnerPhase::Resting);
    CHECK(report.pause.burn_ended_by == BurnEnd::Thermostat);
    CHECK(report.pause.burn_minutes == 0);
    CHECK(report.pause.starts_at_tenths_c == 0);  // only the PID has a margin
}

TEST_CASE("F05 report: a wait for the margin") {
    BurnerRig rig;
    rig.earn_margin();
    begin_wait(rig);
    CHECK(rig.run(31) == 31);
    rig.ask_for(38.2F);
    (void)rig.step();
    const BurnerReport report = rig.diary.report();
    CHECK(report.phase == BurnerPhase::Waiting);
    CHECK(report.pause.reason == PauseReason::LowDemand);
    CHECK(report.pause.asks_tenths_c == 382);
    CHECK(report.pause.asked_at_start_tenths_c == 380);
    CHECK(report.pause.starts_at_tenths_c == 390);
    CHECK(report.pause.until_is == PauseUntil::TimeLimit);
    CHECK(report.pause.until_s == report.since_s + 3600);
    rig.ask_for(39.0F);
    CHECK_FALSE(rig.step());
    CHECK(last_pause(rig).end == PauseEnd::EnoughDemand);
    CHECK(last_pause(rig).reason == PauseReason::LowDemand);
    CHECK(last_pause(rig).asks_tenths_c == 380);
    CHECK(last_pause(rig).starts_at_tenths_c == 390);
    CHECK(last_pause(rig).held_minutes == 1);  // 32 s
}

TEST_CASE("F05 report: a pause ends by the rules") {
    BurnerRig raised;
    raised.earn_margin();
    begin_wait(raised);
    (void)raised.run(100);
    raised.raise_by(0.1F);
    (void)raised.step();
    CHECK(last_pause(raised).end == PauseEnd::TargetRaised);
    CHECK(last_pause(raised).held_minutes == 2);  // 100 s

    BurnerRig cool;
    cool.earn_margin();
    begin_wait(cool);
    (void)cool.run(89);
    cool.cool_by(0.16F);
    (void)cool.step();
    CHECK(last_pause(cool).end == PauseEnd::RoomTooCool);
    CHECK(last_pause(cool).held_minutes == 1);

    BurnerRig satisfied;
    satisfied.earn_margin();
    begin_wait(satisfied);
    (void)satisfied.run(100);
    satisfied.ask_for_nothing();
    (void)satisfied.run(119);
    CHECK(satisfied.diary.report().phase == BurnerPhase::Waiting);
    (void)satisfied.step();
    CHECK(satisfied.diary.report().phase == BurnerPhase::Ready);
    CHECK(last_pause(satisfied).end == PauseEnd::NoDemand);
    CHECK(last_pause(satisfied).held_minutes == 2);  // without the 2 minutes
}

TEST_CASE("F05 report: a pause ends by a limit, by stepping aside or by the setting") {
    BurnerRig limited;
    limited.earn_margin();
    begin_wait(limited);
    CHECK(limited.run(3601) == 3600);
    CHECK(last_pause(limited).end == PauseEnd::TimeLimit);
    CHECK(last_pause(limited).aside == AsideCase::None);
    CHECK(last_pause(limited).held_minutes == 60);
    CHECK(limited.diary.report().phase == BurnerPhase::SteppedAside);
    CHECK(limited.diary.report().aside == AsideCase::TimeLimit);

    BurnerRig faulty;
    faulty.earn_margin();
    begin_wait(faulty);
    (void)faulty.run(100);
    faulty.pass.conditions.boiler_fault = true;
    (void)faulty.step();
    CHECK(last_pause(faulty).end == PauseEnd::SteppedAside);
    CHECK(last_pause(faulty).aside == AsideCase::BoilerFault);
    CHECK(faulty.diary.report().aside == AsideCase::BoilerFault);

    BurnerRig switched;
    switched.earn_margin();
    begin_wait(switched);
    (void)switched.run(100);
    switched.is_on = false;
    (void)switched.step();
    CHECK(last_pause(switched).end == PauseEnd::SwitchedOff);
    CHECK_FALSE(switched.diary.report().is_on);
    CHECK(switched.diary.report().phase == BurnerPhase::Ready);

    BurnerRig broken;  // the rules never do this, so the display part is told so
    broken.earn_margin();
    begin_wait(broken);
    (void)broken.run(100);
    broken.pass.now_ms += 1000;
    broken.notes.aside = AsideCase::SafetyLimit;
    broken.diary.follow(broken.pass, {.is_on = true, .is_held_back = false, .notes = broken.notes});
    CHECK(last_pause(broken).end == PauseEnd::SafetyLimit);
}

TEST_CASE("F05 report: a flickering demand never appears") {
    BurnerRig rig;
    rig.earn_margin();
    for (int flicker = 0; flicker < 50; ++flicker) {
        begin_wait(rig);
        CHECK(rig.run(30) == 30);
        CHECK(rig.diary.report().phase == BurnerPhase::Ready);
        rig.ask_for(45.0F);
        CHECK_FALSE(rig.step());
    }
    CHECK(last_pauses(rig.diary.report()).empty());
    begin_wait(rig);
    (void)rig.run(31);
    rig.ask_for(45.0F);
    (void)rig.step();
    CHECK(last_pauses(rig.diary.report()).size() == 1);
}

TEST_CASE("F05 report: a rest that turns into waiting is one pause, and its time jumps at once but not back") {
    BurnerRig rig;
    rig.begin_rest_with_margin();
    (void)rig.run(60);
    const std::uint32_t start_s = rig.diary.report().since_s;
    const std::uint32_t rest_until_s = start_s + 1470;
    CHECK(rig.diary.report().pause.until_s == rest_until_s);

    rig.ask_for(38.0F);
    (void)rig.step();
    BurnerReport report = rig.diary.report();
    CHECK(report.phase == BurnerPhase::Resting);
    CHECK(report.pause.until_is == PauseUntil::TimeLimit);
    CHECK(report.pause.until_s == start_s + 3600);
    CHECK(report.pause.rest_until_s == rest_until_s);

    rig.ask_for(39.0F);
    (void)rig.run(119);
    CHECK(rig.diary.report().pause.until_is == PauseUntil::TimeLimit);
    (void)rig.step();
    CHECK(rig.diary.report().pause.until_is == PauseUntil::EndOfRest);
    CHECK(rig.diary.report().pause.until_s == rest_until_s);

    rig.ask_for(38.0F);
    (void)rig.run(1500);
    report = rig.diary.report();
    CHECK(report.phase == BurnerPhase::Waiting);
    CHECK(report.since_s == start_s);
    CHECK(report.pause.reason == PauseReason::LastBurn);
    CHECK(report.pause.until_s == start_s + 3600);
    while (rig.step()) {
    }
    CHECK(rig.diary.report().now_s == start_s + 3600);
    CHECK(last_pauses(rig.diary.report()).size() == 1);
    CHECK(last_pause(rig).end == PauseEnd::TimeLimit);
    CHECK(last_pause(rig).reason == PauseReason::LastBurn);
}

TEST_CASE("F05 report: without the PID the time is always the end of the rest") {
    BurnerRig rig(Algorithm::Curve);
    rig.begin_rest();
    rig.ask_for(37.1F);
    (void)rig.run(60);
    const BurnerReport report = rig.diary.report();
    CHECK(report.pause.until_is == PauseUntil::EndOfRest);
    CHECK(report.pause.until_s == report.since_s + 1470);
}

TEST_CASE("F05 report: minutes from a pause less than 30 minutes before make the time earlier") {
    BurnerRig rig;
    rig.earn_margin();
    begin_wait(rig);
    CHECK(rig.run(1200) == 1200);
    rig.ask_for_nothing();
    (void)rig.run(300);
    rig.ask_for(38.0F);
    (void)rig.run(40);
    const BurnerReport report = rig.diary.report();
    CHECK(last_pauses(report).size() == 1);
    CHECK(report.pause.until_s == report.since_s + 2400);
}

TEST_CASE("F05 report: a short gap in the demand and hot water do not move the time") {
    BurnerRig rig;
    rig.earn_margin();
    begin_wait(rig);
    (void)rig.run(600);
    const BurnerReport before = rig.diary.report();
    rig.ask_for_nothing();
    CHECK(rig.run(110) == 0);
    CHECK(rig.diary.report().phase == BurnerPhase::Waiting);
    CHECK(rig.diary.report().pause.until_s == before.pause.until_s);
    rig.ask_for(38.0F);
    rig.pass.boiler = {.flame = true, .ch_active = false, .dhw_active = true};
    CHECK(rig.run(600) == 600);
    rig.pass.boiler = {};
    const BurnerReport after = rig.diary.report();
    CHECK(after.phase == BurnerPhase::Waiting);
    CHECK(after.since_s == before.since_s);
    CHECK(after.pause.until_s == before.pause.until_s);
    while (rig.step()) {
    }
    CHECK(rig.diary.report().now_s == before.pause.until_s);
    CHECK(last_pause(rig).held_minutes == 58);  // 3490 s without the gap
}

TEST_CASE("F05 report: the time stays when the 60 minutes run out in a gap of the demand") {
    BurnerRig rig;
    rig.earn_margin();
    begin_wait(rig);
    REQUIRE(rig.run(3540) == 3540);
    const std::uint32_t until_s = rig.diary.report().pause.until_s;
    REQUIRE(until_s == rig.diary.report().since_s + 3600);
    rig.ask_for_nothing();
    for (int second = 1; second <= 110; ++second) {
        CAPTURE(second);
        CHECK_FALSE(rig.step());
        CHECK(rig.diary.report().pause.until_s == until_s);
        CHECK(rig.diary.report().phase == BurnerPhase::Waiting);
    }
    CHECK(rig.diary.report().now_s > until_s);

    rig.ask_for(38.0F);
    CHECK_FALSE(rig.step());
    CHECK(rig.diary.report().phase == BurnerPhase::SteppedAside);
    CHECK(last_pause(rig).end == PauseEnd::TimeLimit);
}

TEST_CASE("F05 report: a rest in a warm room is not shown") {
    BurnerRig rig(Algorithm::Curve);
    rig.begin_rest();
    rig.ask_for_nothing();
    (void)rig.run(600);
    CHECK(rig.diary.report().phase == BurnerPhase::Ready);
    CHECK(last_pauses(rig.diary.report()).empty());
    rig.ask_for(50.0F);
    (void)rig.run(31);
    const BurnerReport report = rig.diary.report();
    CHECK(report.phase == BurnerPhase::Resting);
    CHECK(report.since_s == report.now_s - 30);
}

TEST_CASE("F05 report: a rest that ends unseen in a gap of the demand") {
    struct Case {
        Algorithm algorithm;
        float wanted_c;  // after the gap
        BurnerPhase phase;
        PauseEnd end;
    };
    for (const Case& now : {Case{Algorithm::Curve, 50.0F, BurnerPhase::Ready, PauseEnd::RestOver},
                            Case{Algorithm::Pid, 50.0F, BurnerPhase::Ready, PauseEnd::EnoughDemand},
                            Case{Algorithm::Pid, 38.0F, BurnerPhase::Waiting, PauseEnd::EnoughDemand}}) {
        CAPTURE(static_cast<int>(now.algorithm));
        CAPTURE(now.wanted_c);
        BurnerRig rig(now.algorithm);
        rig.begin_rest_with_margin();
        (void)rig.run(1430);
        rig.ask_for_nothing();
        (void)rig.run(100);
        CHECK(rig.diary.report().phase == BurnerPhase::Resting);
        rig.ask_for(now.wanted_c);
        (void)rig.step();
        CHECK(rig.diary.report().phase == now.phase);
        rig.ask_for(50.0F);
        (void)rig.step();
        CHECK(last_pauses(rig.diary.report()).size() == 1);
        CHECK(last_pause(rig).end == now.end);
    }
}

TEST_CASE("F05 report: stepping aside has one start, whatever the reason is in between") {
    BurnerRig rig;
    (void)rig.run(100);
    rig.pass.conditions.boiler_fault = true;
    (void)rig.step();
    const std::uint32_t start_s = rig.diary.report().now_s;
    (void)rig.run(50);
    rig.pass.conditions.boiler_fault = false;
    rig.pass.conditions.calibrating = true;
    (void)rig.run(50);
    CHECK(rig.diary.report().phase == BurnerPhase::SteppedAside);
    CHECK(rig.diary.report().aside == AsideCase::Calibration);
    CHECK(rig.diary.report().since_s == start_s);
    rig.pass.conditions.calibrating = false;
    (void)rig.step();
    CHECK(rig.diary.report().phase == BurnerPhase::Ready);
    CHECK(rig.diary.report().aside == AsideCase::None);
    rig.pass.conditions.calibrating = true;
    (void)rig.step();
    CHECK(rig.diary.report().since_s == start_s + 102);
}

}  // namespace
