// F05, burner protection: what the page gets. Every expected answer is from docs/features/F05-burner-protection.md,
// "Web page".
#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <string_view>

#include "ot3/burner_report.h"
#include "web_bench.h"

namespace {

using namespace ot3::control;
using namespace ot3::test;
using ot3::network::Answer;
using ot3::network::Method;

constexpr std::uint32_t kNowS = 100'000;

BurnerReport resting() {
    BurnerReport report;
    report.is_on = true;
    report.phase = BurnerPhase::Resting;
    report.now_s = kNowS;
    report.since_s = kNowS - 600;
    report.pause = {
        .reason = PauseReason::LastBurn,
        .burn_ended_by = BurnEnd::Boiler,
        .until_is = PauseUntil::TimeLimit,
        .burn_minutes = 6,
        .asks_tenths_c = 382,
        .asked_at_start_tenths_c = 371,
        .starts_at_tenths_c = 390,
        .room_limit_tenths_c = 217,
        .until_s = kNowS + 3000,
        .rest_until_s = kNowS + 900,
    };
    report.day = {.hours = 24, .pauses = 5, .paused_minutes = 96, .heating_starts = 4, .burn_average_minutes = 17};
    report.pauses[0] = {
        .start_s = kNowS - 7200, .held_minutes = 25, .burn_minutes = 6, .reason = PauseReason::LastBurn};
    report.pauses[1] = {.start_s = kNowS - 12'600,
                        .held_minutes = 12,
                        .asks_tenths_c = 382,
                        .starts_at_tenths_c = 390,
                        .end = PauseEnd::EnoughDemand};
    report.pauses[2] = {.start_s = kNowS - 80'000,
                        .held_minutes = 8,
                        .reason = PauseReason::LastBurn,
                        .burn_ended_by = BurnEnd::Thermostat,
                        .end = PauseEnd::SteppedAside,
                        .aside = AsideCase::BoilerFault};
    report.pause_count = 3;
    return report;
}

/// Without the line breaks and blanks between the members.
std::string packed(std::string_view text) {
    std::string result;
    bool is_in_text = false;
    for (const char character : text) {
        is_in_text ^= character == '"';
        if (is_in_text || std::string_view(" \t\r\n").find(character) == std::string_view::npos) {
            result += character;
        }
    }
    return result;
}

std::string answer(WebBench& bench, std::string_view path) {
    const Answer given = bench.get(path);
    CHECK(given.status == 200);
    return packed(given.text);
}

std::string now_of(const BurnerReport& report) {
    WebBench bench;
    bench.unit.readings.burner_protection = &report;
    const std::string status = answer(bench, "/system-status");
    constexpr std::string_view kName = R"("burnerProtectionNow":)";
    const std::size_t begin = status.find(kName);
    REQUIRE(begin != std::string::npos);
    const std::string now = status.substr(begin + kName.size(), status.find('}', begin) + 1 - begin - kName.size());
    CHECK(answer(bench, "/burner-protection").starts_with("{\"now\":" + now));  // the same object
    return now;
}

TEST_CASE("F05 off: every answer but its own is that without it, to the byte") {
    BurnerReport filled = resting();  // as if something had been left behind
    filled.is_on = false;
    std::size_t compared = 0;
    for (const ot3::network::Route& route : ot3::network::all_routes()) {
        if (route.method != Method::Get || route.path == "/burner-protection") {
            continue;
        }
        CAPTURE(route.path);
        WebBench without;
        WebBench with;
        with.unit.readings.burner_protection = &filled;
        const std::string before(without.get(route.path).text);
        CHECK(before == with.get(route.path).text);
        CHECK(before.find("burnerProtectionNow") == std::string::npos);
        ++compared;
    }
    CHECK(compared >= 10);
}

TEST_CASE("F05 off: only the starts of the last 24 hours are told, to compare with; nothing of pauses") {
    BurnerReport report = resting();
    report.is_on = false;
    WebBench bench;
    CHECK(answer(bench, "/burner-protection") == "{}");  // the control has not run yet
    bench.unit.readings.burner_protection = &report;
    CHECK(answer(bench, "/burner-protection") ==
          R"({"day":{"hours":24,"heating_starts":4,"burn_average_minutes":17}})");
    report.day = {};
    CHECK(answer(bench, "/burner-protection") == R"({"day":{"hours":0,"heating_starts":0}})");
}

TEST_CASE("F05 in a reduced start: nothing is counted, so no count is told, not even 0 (decision 68)") {
    BurnerReport report = resting();
    WebBench bench;
    bench.unit.readings.burner_protection = &report;
    bench.unit.readings.reduced_start.active = true;
    for (const bool is_on : {false, true}) {
        report.is_on = is_on;
        CHECK(answer(bench, "/burner-protection") == "{}");
    }
}

TEST_CASE("F05 on: a rest with everything in it") {
    CHECK(now_of(resting()) ==
          R"({"phase":"resting","since_s":600,"until_left_s":3000,"until_is":"time limit","rest_left_s":900,)"
          R"("reason":"last burn","burn_minutes":6,"burn_ended_by":"boiler","asks_c":38.2,"starts_at_c":39,)"
          R"("room_limit_c":21.7})");
}

TEST_CASE("F05 on: what does not apply is missing") {
    BurnerReport report = resting();
    report.pause.starts_at_tenths_c = 0;  // not the PID
    report.pause.until_is = PauseUntil::EndOfRest;
    report.pause.until_s = report.pause.rest_until_s;
    CHECK(now_of(report) ==
          R"({"phase":"resting","since_s":600,"until_left_s":900,"until_is":"end of rest","rest_left_s":900,)"
          R"("reason":"last burn","burn_minutes":6,"burn_ended_by":"boiler","room_limit_c":21.7})");

    report = resting();
    report.phase = BurnerPhase::Waiting;
    report.pause.reason = PauseReason::LowDemand;
    CHECK(now_of(report) == R"({"phase":"waiting","since_s":600,"until_left_s":3000,"until_is":"time limit",)"
                            R"("reason":"low demand","asks_c":38.2,"starts_at_c":39,"room_limit_c":21.7})");

    report.phase = BurnerPhase::SteppedAside;
    report.aside = AsideCase::BoilerFault;
    CHECK(now_of(report) == R"({"phase":"stepped aside","since_s":600,"stepped_aside_because":"boiler fault"})");
    report.aside = AsideCase::RoomCoolsTooFast;
    report.aside_until_s = report.since_s + 86'400;
    CHECK(now_of(report) == R"({"phase":"stepped aside","since_s":600,"stepped_aside_because":"room cools too fast",)"
                            R"("aside_left_s":85800})");

    report.phase = BurnerPhase::Ready;
    CHECK(now_of(report) == R"({"phase":"ready"})");
}

TEST_CASE("F05 on: a hint, in every phase") {
    BurnerReport report = resting();
    report.phase = BurnerPhase::Ready;
    report.hint = BurnerHint::TargetRaisedOften;
    CHECK(now_of(report) == R"({"phase":"ready","hint":"target raised often"})");
    report.phase = BurnerPhase::Waiting;
    CHECK(now_of(report).starts_with(R"({"phase":"waiting","hint":"target raised often","since_s":600,)"));
}

TEST_CASE("F05 on: a time that is over is 0, never a huge number") {
    BurnerReport report = resting();
    report.pause.until_s = kNowS - 1;
    report.pause.rest_until_s = kNowS - 1;
    report.since_s = kNowS + 1;
    const std::string now = now_of(report);
    for (const char* member : {R"("since_s":0,)", R"("until_left_s":0,)", R"("rest_left_s":0,)"}) {
        CAPTURE(member);
        CHECK(now.find(member) != std::string::npos);
    }
}

TEST_CASE("F05 on: the last day and the last pauses, the newest first") {
    BurnerReport report = resting();
    WebBench bench;
    bench.unit.readings.burner_protection = &report;
    const std::string text = answer(bench, "/burner-protection");
    CHECK(text.ends_with(
        R"("day":{"hours":24,"pauses":5,"paused_minutes":96,"heating_starts":4,"burn_average_minutes":17},"events":[)"
        R"({"ago_s":7200,"held_minutes":25,"reason":"last burn","burn_minutes":6,"burn_ended_by":"boiler",)"
        R"("end":"rest over"},)"
        R"({"ago_s":12600,"held_minutes":12,"reason":"low demand","asks_c":38.2,"starts_at_c":39,)"
        R"("end":"enough demand"},)"
        R"({"ago_s":80000,"held_minutes":8,"reason":"last burn","burn_minutes":0,"burn_ended_by":"thermostat",)"
        R"("end":"stepped aside","case":"boiler fault"}]})"));

    report.day = {};
    report.pause_count = 0;
    CHECK(answer(bench, "/burner-protection")
              .ends_with(R"("day":{"hours":0,"pauses":0,"paused_minutes":0,"heating_starts":0},"events":[]})"));
}

TEST_CASE("F05 on: the longest answer has room") {
    BurnerReport report = resting();
    report.pause_count = BurnerReport::kMostPauses;
    std::ranges::fill(report.pauses, PauseRecord{.held_minutes = 60'000,
                                                 .burn_minutes = 60'000,
                                                 .asks_tenths_c = -1234,
                                                 .starts_at_tenths_c = -1234,
                                                 .reason = PauseReason::LastBurn,
                                                 .burn_ended_by = BurnEnd::Thermostat,
                                                 .end = PauseEnd::SteppedAside,
                                                 .aside = AsideCase::BuiltinSensor});
    WebBench bench({}, 8192);
    bench.unit.readings.burner_protection = &report;
    CHECK(answer(bench, "/burner-protection").size() > 2000);
}

}  // namespace
