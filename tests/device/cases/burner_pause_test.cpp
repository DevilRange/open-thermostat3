#include <doctest/doctest.h>

#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>

#include "../../../firmware/components/app/src/screen_part.h"
#include "ot3/screen/status_line.h"

// From the core's report about the burner protection to the lines on the heating page. Expected texts and times:
// docs/features/F05-burner-protection.md, "Screen of the thermostat".
namespace {

using ot3::app::shown_pause;
using ot3::control::AsideCase;
using ot3::control::BurnerHint;
using ot3::control::BurnerPhase;
using ot3::control::BurnerReport;
using ot3::control::PauseReason;
using ot3::control::PauseUntil;
namespace screen = ot3::screen;

struct Lines {
    std::string status;
    std::string above;
    bool operator==(const Lines&) const = default;
};

Lines lines(const BurnerReport& report) {
    screen::View view;
    view.heating.mode = screen::HeatingMode::Heat;
    view.boiler.link = screen::BoilerLink::Answering;
    view.boiler.activity = "idle";
    view.room_sensor.works = true;
    view.pause = shown_pause(report);
    const screen::StatusLine line = screen::heating_status(view);
    return {.status = std::string(line.text.view()),
            .above = std::string(line.is_pause ? screen::pause_reason(view.pause).view() : "")};
}

BurnerReport paused(BurnerPhase phase, PauseReason reason, std::uint16_t burn_minutes, std::uint32_t left_s) {
    constexpr std::uint32_t kNowS = 100'000;
    BurnerReport report;
    report.is_on = true;
    report.phase = phase;
    report.now_s = kNowS;
    report.since_s = kNowS - 31;
    report.pause.reason = reason;
    report.pause.burn_minutes = burn_minutes;
    report.pause.until_s = kNowS + left_s;
    return report;
}

const Lines kAsTheOriginal{.status = "idle", .above = ""};

}  // namespace

TEST_CASE("a pause of the burner protection in the words of the page") {
    CHECK(lines(paused(BurnerPhase::Resting, PauseReason::LastBurn, 6, 3060)) ==
          Lines{.status = "resting, at most 51 min", .above = "burner protection: last burn 6 min"});
    CHECK(lines(paused(BurnerPhase::Resting, PauseReason::LastBurn, 0, 900)) ==
          Lines{.status = "resting, at most 15 min", .above = "burner protection: last burn < 1 min"});
    CHECK(lines(paused(BurnerPhase::Waiting, PauseReason::LowDemand, 0, 2100)) ==
          Lines{.status = "waiting, at most 35 min", .above = "burner protection: low demand"});
    // After the rest it waits: the demand of now counts, not the burn that the pause began with.
    CHECK(lines(paused(BurnerPhase::Waiting, PauseReason::LastBurn, 6, 2100)) ==
          Lines{.status = "waiting, at most 35 min", .above = "burner protection: low demand"});
}

TEST_CASE("what the time is, end of the rest or time limit, makes no difference on the screen") {
    BurnerReport report = paused(BurnerPhase::Resting, PauseReason::LastBurn, 6, 1200);
    for (const PauseUntil until_is : {PauseUntil::EndOfRest, PauseUntil::TimeLimit}) {
        report.pause.until_is = until_is;
        CHECK(lines(report).status == "resting, at most 20 min");
    }
}

TEST_CASE("without a pause the line is the original's: switched off, ready with any hint, stepped aside for any case") {
    BurnerReport report = paused(BurnerPhase::Resting, PauseReason::LastBurn, 6, 3060);
    report.is_on = false;
    CHECK(lines(report) == kAsTheOriginal);
    CHECK(lines({}) == kAsTheOriginal);

    report = paused(BurnerPhase::Ready, PauseReason::LastBurn, 6, 3060);
    for (int hint = 0; hint <= static_cast<int>(BurnerHint::NoFlameReported); ++hint) {
        report.hint = static_cast<BurnerHint>(hint);
        CHECK(lines(report) == kAsTheOriginal);
    }
    report.phase = BurnerPhase::SteppedAside;
    for (int aside = 0; aside <= static_cast<int>(AsideCase::RoomCoolsTooFast); ++aside) {
        report.aside = static_cast<AsideCase>(aside);
        CHECK(lines(report) == kAsTheOriginal);
    }
}

TEST_CASE("the minutes only fall, never promise too little and never reach 0") {
    constexpr std::uint32_t kLongestS = 3600;
    int changes = 0;
    std::uint32_t before = 60;
    BurnerReport report = paused(BurnerPhase::Resting, PauseReason::LastBurn, 6, kLongestS);
    const std::uint32_t end_s = report.pause.until_s;
    for (; report.now_s < end_s; ++report.now_s) {
        const std::uint32_t left_s = end_s - report.now_s;
        const std::uint32_t minutes = shown_pause(report).minutes_left.value_or(0);
        REQUIRE(minutes >= 1);
        REQUIRE(minutes <= before);
        REQUIRE(minutes * 60 >= left_s);
        REQUIRE((minutes == 1 || (minutes - 1) * 60 < left_s));
        changes += minutes != before ? 1 : 0;
        before = minutes;
    }
    CHECK(changes == 59);
}

// With a heating curve the room may stop asking for heat just before the end of a rest. The phase stays for up to
// 2 min then, but nothing is held back any more, and the page says so.
TEST_CASE("when its time is over a pause is not shown any more, also while the phase stays") {
    constexpr std::uint32_t kLongestGapS = 120;
    for (const BurnerPhase phase : {BurnerPhase::Resting, BurnerPhase::Waiting}) {
        BurnerReport report = paused(phase, PauseReason::LastBurn, 6, 1);
        CHECK_FALSE(lines(report) == kAsTheOriginal);
        for (std::uint32_t second = 0; second <= kLongestGapS; ++second) {
            ++report.now_s;
            REQUIRE(lines(report) == kAsTheOriginal);
        }
    }
}
