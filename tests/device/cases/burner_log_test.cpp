// The two lines of burner protection on the serial console. Expected texts: docs/features/F05-burner-protection.md,
// "Log".
#include "burner_log.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <string>
#include <vector>

namespace {

using namespace ot3::control;

constexpr std::uint32_t kStartS = 5'000;
constexpr float kTooCoolK = 0.38F;

/// What the log says to these copies of the report, one after the other.
std::vector<std::string> lines(const std::vector<BurnerReport>& reports) {
    ot3::app::BurnerLog log;
    std::vector<std::string> said;
    for (const BurnerReport& report : reports) {
        if (const std::string line(log.follow(report, kTooCoolK).view()); !line.empty()) {
            said.push_back(line);
        }
    }
    return said;
}

/// A pause since `start_s` that is `seconds` old and ends after `minutes` at the latest.
BurnerReport paused(BurnerPhase phase, std::uint32_t seconds, std::uint32_t minutes, std::uint32_t start_s = kStartS) {
    BurnerReport report;
    report.is_on = true;
    report.phase = phase;
    report.now_s = start_s + seconds;
    report.since_s = start_s;
    report.pause.until_s = start_s + (minutes * 60);
    return report;
}

BurnerReport after_burn(std::uint16_t minutes, BurnEnd ended_by) {
    BurnerReport report = paused(BurnerPhase::Resting, 31, 60);
    report.pause.reason = PauseReason::LastBurn;
    report.pause.burn_minutes = minutes;
    report.pause.burn_ended_by = ended_by;
    return report;
}

/// The pause has ended after 18 minutes of holding back; `now` is what comes after it.
BurnerReport over(PauseEnd end, AsideCase aside = AsideCase::None, BurnerReport now = {}) {
    now.is_on = end != PauseEnd::SwitchedOff;
    if (aside != AsideCase::None) {
        now.phase = BurnerPhase::SteppedAside;
        now.aside = aside;
    }
    now.pauses.front() = {.start_s = kStartS, .held_minutes = 18, .end = end, .aside = aside};
    now.pause_count = 1;
    return now;
}

std::string line_of_end(PauseEnd end, AsideCase aside = AsideCase::None) {
    const std::vector<std::string> said = lines({paused(BurnerPhase::Waiting, 31, 35), over(end, aside)});
    REQUIRE(said.size() == 2);
    return said.back();
}

}  // namespace

TEST_CASE("the log says when a pause begins, how long it may last and why") {
    CHECK(lines({after_burn(6, BurnEnd::Boiler)}) ==
          std::vector<std::string>{
              "Burner protection: heating rests, at most 60 min (last burn 6 min, ended by the boiler)"});
    CHECK(lines({after_burn(0, BurnEnd::Thermostat)}) ==
          std::vector<std::string>{
              "Burner protection: heating rests, at most 60 min (last burn under 1 min, ended by the thermostat)"});
    CHECK(lines({paused(BurnerPhase::Waiting, 31, 35)}) ==
          std::vector<std::string>{"Burner protection: heating waits, at most 35 min (low demand)"});
}

TEST_CASE("the log says how a pause ended, and nothing of heating if that may stay off") {
    CHECK(line_of_end(PauseEnd::RoomTooCool) == "Burner protection: heating again after 18 min (room too cool)");
    CHECK(line_of_end(PauseEnd::RestOver) == "Burner protection: heating again after 18 min (rest over)");
    CHECK(line_of_end(PauseEnd::SwitchedOff) == "Burner protection: heating again after 18 min (switched off)");
    CHECK(line_of_end(PauseEnd::NoDemand) == "Burner protection: pause over after 18 min (no demand)");
    CHECK(line_of_end(PauseEnd::SteppedAside, AsideCase::BoilerFault) ==
          "Burner protection: pause over after 18 min (stepped aside: boiler fault)");
}

TEST_CASE("a pause has two lines, however often the log looks and whatever it turns into") {
    BurnerReport later = after_burn(6, BurnEnd::Boiler);
    later.now_s += 300;
    BurnerReport waiting = later;
    waiting.phase = BurnerPhase::Waiting;
    const BurnerReport ended = over(PauseEnd::EnoughDemand);
    CHECK(lines({after_burn(6, BurnEnd::Boiler), later, waiting, ended, ended}).size() == 2);
}

TEST_CASE("if the next pause runs already, both the end and the begin are told") {
    const BurnerReport first = paused(BurnerPhase::Waiting, 31, 35);
    const BurnerReport next = paused(BurnerPhase::Waiting, 31, 20, kStartS + 1'200);
    const BurnerReport both = over(PauseEnd::EnoughDemand, AsideCase::None, next);
    CHECK(lines({first, both, both, both}) ==
          std::vector<std::string>{"Burner protection: heating waits, at most 35 min (low demand)",
                                   "Burner protection: heating again after 18 min (enough demand)",
                                   "Burner protection: heating waits, at most 20 min (low demand)"});
}

TEST_CASE(
    "the day aside has one line, with how cool the room is, also when another reason stands before it for a time") {
    constexpr std::uint32_t kDayS = 86'400;
    BurnerReport day;
    day.is_on = true;
    day.phase = BurnerPhase::SteppedAside;
    day.aside = AsideCase::RoomCoolsTooFast;
    day.now_s = kStartS;
    day.since_s = kStartS;
    day.aside_until_s = kStartS + kDayS;
    BurnerReport fault = day;
    fault.aside = AsideCase::BoilerFault;
    fault.aside_until_s = 0;
    BurnerReport later = day;
    later.now_s += 600;
    later.aside_until_s += 1;  // rounded another way
    BurnerReport next_day = day;
    next_day.now_s += 2 * kDayS;
    next_day.aside_until_s += 2 * kDayS;
    const std::string line = "Burner protection: left alone for 24 h, the room got 0.4 K too cool after a pause";
    CHECK(lines({day, day, fault, later, later}) == std::vector<std::string>{line});
    CHECK(lines({day, next_day}) == std::vector<std::string>{line, line});
    day.is_on = false;
    CHECK(lines({day}).empty());
}

TEST_CASE("nothing to tell: switched off, or no pause of its own time") {
    CHECK(lines({BurnerReport{}, BurnerReport{}}).empty());
    CHECK(lines({over(PauseEnd::RestOver)}).empty());  // of the time before the log began
}
