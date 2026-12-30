// F05, burner protection: the list of pauses, the words and the roundings of its report. Every expected value is from
// docs/features/F05-burner-protection.md, "The report".
#include <doctest/doctest.h>

#include <cstddef>
#include <utility>

#include "burner_rig.h"

namespace {

using namespace ot3::control;
using namespace ot3::test;

TEST_CASE("F05 report: the last ten pauses, the newest first") {
    BurnerRig rig;
    rig.earn_margin();
    for (int number = 1; number <= 13; ++number) {
        rig.ask_for_nothing();
        (void)rig.run(5);
        rig.ask_for(38.0F);
        (void)rig.run(60 * number);
        rig.ask_for(45.0F);
        (void)rig.step();
    }
    const BurnerReport report = rig.diary.report();
    REQUIRE(last_pauses(report).size() == 10);
    for (int index = 0; index < 10; ++index) {
        CHECK(last_pauses(report)[static_cast<std::size_t>(index)].held_minutes == 13 - index);
    }
}

TEST_CASE("F05 report: the room temperature that ends a pause, rounded down in whole tenths") {
    for (int target_tenths = 50; target_tenths <= 300; ++target_tenths) {
        for (int limit_tenths = 1; limit_tenths <= 5; ++limit_tenths) {
            BurnerRig rig;
            rig.level = protection_level({.level = 2, .limit_k = static_cast<float>(limit_tenths) / 10.0F}).value();
            rig.pass.target_c = static_cast<float>(target_tenths) / 10.0F;
            rig.pass.room_c = 20.0F;
            (void)rig.step();
            CHECK(rig.notes.room_limit_tenths_c == target_tenths - limit_tenths);
        }
    }
    struct Case {
        float moved_up_k;
        int limit_tenths;
    };
    for (const Case& now : {Case{0.25F, 211}, Case{0.05F, 209}, Case{0.0F, 208}}) {  // 21.1, 20.9 and 20.85
        BurnerRig rig(Algorithm::Curve);
        rig.pass.switch_off_k = defaults::kBandTopK + now.moved_up_k;
        (void)rig.step();
        CHECK(rig.notes.room_limit_tenths_c == now.limit_tenths);
    }
}

TEST_CASE("F05 report: the time is rounded up and never 0") {
    BurnerReport report;
    report.now_s = 1000;
    for (const auto& [left_s, minutes] : {std::pair{0U, 1U}, {1U, 1U}, {60U, 1U}, {61U, 2U}, {3600U, 60U}}) {
        report.pause.until_s = report.now_s + left_s;
        CHECK(minutes_left(report) == minutes);
    }
    report.pause.until_s = 900;
    CHECK(minutes_left(report) == 1);
}

TEST_CASE("F05: there is a pause to show only while it is on, rests or waits, and the end is still to come") {
    BurnerReport report;
    report.is_on = true;
    report.now_s = 1'000;
    for (const BurnerPhase phase :
         {BurnerPhase::Ready, BurnerPhase::Resting, BurnerPhase::Waiting, BurnerPhase::SteppedAside}) {
        CAPTURE(text_of(phase));
        report.phase = phase;
        const bool can_be = phase == BurnerPhase::Resting || phase == BurnerPhase::Waiting;
        report.pause.until_s = 1'001;
        CHECK(is_paused(report) == can_be);
        report.is_on = false;
        CHECK_FALSE(is_paused(report));
        report.is_on = true;
        for (const std::uint32_t until_s : {1'000U, 999U, 0U}) {
            report.pause.until_s = until_s;
            CHECK_FALSE(is_paused(report));
        }
    }
}

TEST_CASE("F05 report: the words, which stay as they are once released") {
    CHECK(text_of(BurnerPhase::Ready) == "ready");
    CHECK(text_of(BurnerPhase::Resting) == "resting");
    CHECK(text_of(BurnerPhase::Waiting) == "waiting");
    CHECK(text_of(BurnerPhase::SteppedAside) == "stepped aside");
    CHECK(text_of(PauseReason::LastBurn) == "last burn");
    CHECK(text_of(PauseReason::LowDemand) == "low demand");
    CHECK(text_of(BurnEnd::Boiler) == "boiler");
    CHECK(text_of(BurnEnd::Thermostat) == "thermostat");
    CHECK(text_of(PauseUntil::EndOfRest) == "end of rest");
    CHECK(text_of(PauseUntil::TimeLimit) == "time limit");
    CHECK(text_of(PauseEnd::RestOver) == "rest over");
    CHECK(text_of(PauseEnd::EnoughDemand) == "enough demand");
    CHECK(text_of(PauseEnd::RoomTooCool) == "room too cool");
    CHECK(text_of(PauseEnd::TargetRaised) == "target raised");
    CHECK(text_of(PauseEnd::NoDemand) == "no demand");
    CHECK(text_of(PauseEnd::TimeLimit) == "time limit");
    CHECK(text_of(PauseEnd::SafetyLimit) == "safety limit");
    CHECK(text_of(PauseEnd::SteppedAside) == "stepped aside");
    CHECK(text_of(PauseEnd::SwitchedOff) == "switched off");
    CHECK(text_of(BurnerHint::WaterLimitTooLow) == "water limit too low");
    CHECK(text_of(BurnerHint::WaterNotWarmEnough) == "water not warm enough");
    CHECK(text_of(BurnerHint::TargetRaisedOften) == "target raised often");
    CHECK(text_of(BurnerHint::NoFlameReported) == "no flame reported");
}

}  // namespace
