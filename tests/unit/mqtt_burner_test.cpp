// Burner protection in the state message (docs/features/F05-burner-protection.md, "Home Assistant"): the object and its
// times.
#include "ot3/mqtt_burner.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "json.h"
#include "mqtt_burner_bench.h"
#include "ot3/mqtt_state.h"

namespace {

using namespace ot3;
using control::AsideCase;
using control::BurnerHint;
using control::BurnerPhase;
using control::BurnerReport;
using control::PauseEnd;
using ot3::test::Names;
using Bench = ot3::test::BurnerBench;

constexpr std::int64_t kNoonS = 1'798'632'000;  // 2026-12-30 12:00:00 UTC

/// A rest after a burn of 6 min, 10 min old, with the PID.
BurnerReport resting() {
    BurnerReport report;
    report.is_on = true;
    report.phase = BurnerPhase::Resting;
    report.now_s = 5'000;
    report.since_s = 4'400;
    report.pause = {
        .reason = control::PauseReason::LastBurn,
        .burn_ended_by = control::BurnEnd::Boiler,
        .until_is = control::PauseUntil::TimeLimit,
        .burn_minutes = 6,
        .asks_tenths_c = 385,
        .asked_at_start_tenths_c = 382,
        .starts_at_tenths_c = 390,
        .room_limit_tenths_c = 217,
        .until_s = 5'000 + 3'000,
        .rest_until_s = 5'000 + 900,
    };
    return report;
}

std::vector<std::string> names_of(const json::Value& object) {
    std::vector<std::string> names;
    for (const auto& [name, value] : object.members()) {
        names.push_back(name);
    }
    return names;
}

TEST_CASE("F05: the state message during a rest, a wait, beside the control and when nothing is held back") {
    Bench bench;
    bench.switch_on();
    bench.live.burner = resting();
    mqtt::BurnerClock clock;
    bench.live.burner_times = clock.tell(bench.live.burner, kNoonS);
    const json::Value rest = bench.object();
    CHECK(names_of(rest) == Names{"phase", "until", "rest_until", "until_is", "reason", "burn_minutes", "burn_ended_by",
                                  "asks_c", "starts_at_c", "room_limit_c", "hours", "pauses_24h", "paused_minutes_24h",
                                  "heating_starts_24h"});
    CHECK(rest["phase"].text() == "resting");
    CHECK(rest["until"].text() == "2026-12-30T12:50:00+00:00");
    CHECK(rest["rest_until"].text() == "2026-12-30T12:15:00+00:00");
    CHECK(rest["until_is"].text() == "time limit");
    CHECK(rest["reason"].text() == "last burn");
    CHECK(rest["burn_minutes"].number() == 6);
    CHECK(rest["burn_ended_by"].text() == "boiler");
    CHECK(rest["asks_c"].number() == doctest::Approx(38.2));  // that of the start of the pause
    CHECK(rest["starts_at_c"].number() == doctest::Approx(39.0));
    CHECK(rest["room_limit_c"].number() == doctest::Approx(21.7));

    bench.live.burner.phase = BurnerPhase::Waiting;
    bench.live.burner.pause.reason = control::PauseReason::LowDemand;
    bench.live.burner_times = clock.tell(bench.live.burner, kNoonS);
    const json::Value wait = bench.object();
    CHECK(names_of(wait) == Names{"phase", "until", "rest_until", "until_is", "reason", "asks_c", "starts_at_c",
                                  "room_limit_c", "hours", "pauses_24h", "paused_minutes_24h", "heating_starts_24h"});
    CHECK(wait["rest_until"].is_null());
    CHECK_FALSE(wait["until"].is_null());

    bench.live.burner.pause.starts_at_tenths_c = 0;  // not the PID
    CHECK_FALSE(bench.object().has("asks_c"));

    bench.live.burner.phase = BurnerPhase::SteppedAside;
    bench.live.burner.aside = AsideCase::ColdRoom;
    bench.live.burner_times = clock.tell(bench.live.burner, kNoonS);
    const json::Value aside = bench.object();
    CHECK(names_of(aside) == Names{"phase", "until", "rest_until", "stepped_aside_because", "hours", "pauses_24h",
                                   "paused_minutes_24h", "heating_starts_24h"});
    CHECK(aside["until"].is_null());
    CHECK(aside["stepped_aside_because"].text() == text_of(AsideCase::ColdRoom));
    CHECK_FALSE(aside.has("aside_until"));

    bench.live.burner.phase = BurnerPhase::Ready;
    CHECK_FALSE(bench.object().has("stepped_aside_because"));
}

TEST_CASE("F05: a room that cools too fast: the reason and until when, no pause") {
    Bench bench;
    bench.switch_on();
    BurnerReport& report = bench.live.burner;
    report = resting();
    report.phase = BurnerPhase::SteppedAside;
    report.aside = AsideCase::RoomCoolsTooFast;
    report.aside_until_s = report.now_s + 86'400;
    mqtt::BurnerClock clock;
    bench.live.burner_times = clock.tell(report, std::nullopt);
    CHECK(bench.object()["aside_until"].is_null());  // no clock, as with the times of a pause
    bench.live.burner_times = clock.tell(report, kNoonS);
    const json::Value object = bench.object();
    CHECK(names_of(object) == Names{"phase", "until", "rest_until", "stepped_aside_because", "aside_until", "hours",
                                    "pauses_24h", "paused_minutes_24h", "heating_starts_24h"});
    CHECK(object["phase"].text() == "stepped aside");
    CHECK(object["stepped_aside_because"].text() == "room cools too fast");
    CHECK(object["aside_until"].text() == "2026-12-31T12:00:00+00:00");
    CHECK(object["until"].is_null());
    report.now_s += 100;
    CHECK(clock.tell(report, kNoonS + 101) == bench.live.burner_times);  // it does not flicker by a second
    report.aside = AsideCase::BoilerFault;
    report.aside_until_s = 0;
    CHECK(clock.tell(report, kNoonS + 101) == mqtt::BurnerTimes{});
}

TEST_CASE("F05: once the end of a pause has passed it is ready, although the phase stays in a gap of the demand") {
    for (const BurnerPhase phase : {BurnerPhase::Resting, BurnerPhase::Waiting}) {
        Bench bench;
        bench.switch_on();
        mqtt::BurnerClock clock;
        BurnerReport& report = bench.live.burner;
        report = resting();
        report.phase = phase;
        report.now_s = report.pause.until_s - 1;
        bench.live.burner_times = clock.tell(report, kNoonS);
        const json::Value before = bench.object();
        CHECK(before["phase"].text() == text_of(phase));
        CHECK(before["until"].text() == "2026-12-30T12:00:01+00:00");
        for (const std::uint32_t since_s : {0U, 1U, 119U}) {
            report.now_s = report.pause.until_s + since_s;
            bench.live.burner_times = clock.tell(report, kNoonS + 1 + since_s);
            const json::Value after = bench.object();
            CHECK(names_of(after) == Names{"phase", "until", "rest_until", "hours", "pauses_24h", "paused_minutes_24h",
                                           "heating_starts_24h"});
            CHECK(after["phase"].text() == "ready");
            CHECK(after["until"].is_null());
            CHECK(after["rest_until"].is_null());
        }
    }
}

TEST_CASE("F05: hint, last pause and the last 24 hours are attributes too") {
    Bench bench;
    bench.switch_on();
    BurnerReport& report = bench.live.burner;
    report.hint = BurnerHint::TargetRaisedOften;
    CHECK(bench.object()["hint"].text() == text_of(BurnerHint::TargetRaisedOften));
    CHECK_FALSE(bench.object().has("last_end"));
    report.pause_count = 2;
    report.pauses[0] = {.held_minutes = 18, .end = PauseEnd::RoomTooCool};
    report.pauses[1] = {.held_minutes = 40, .end = PauseEnd::RestOver};
    report.day = {.hours = 24, .pauses = 5, .paused_minutes = 96, .heating_starts = 4, .burn_average_minutes = 17};
    const json::Value object = bench.object();
    CHECK(object["last_end"].text() == "room too cool");
    CHECK(object["last_minutes"].number() == 18);
    CHECK(object["hours"].number() == 24);
    CHECK(object["pauses_24h"].number() == 5);
    CHECK(object["paused_minutes_24h"].number() == 96);
    CHECK(object["heating_starts_24h"].number() == 4);
    CHECK(object["burn_average_minutes_24h"].number() == 17);
    report.day.heating_starts = 0;
    CHECK_FALSE(bench.object().has("burn_average_minutes_24h"));
}

/// The words of a field for all values of its type: each is there, and none twice.
template <typename Word>
void check_words(Bench& bench, Word& field, Word last, const char* name) {
    std::set<std::string> words;
    for (int value = 0; value <= static_cast<int>(last); ++value) {
        CAPTURE(name);
        CAPTURE(value);
        field = static_cast<Word>(value);
        if (text_of(field).empty()) {
            CHECK_FALSE(bench.object().has(name));  // None
            continue;
        }
        const std::string word = bench.object()[name].text();
        CHECK(word == text_of(field));
        CHECK(words.insert(word).second);
    }
    CHECK(words.size() >= static_cast<std::size_t>(last));
    field = {};
}

TEST_CASE("F05: every phase, reason, end, case and hint has its own word in the state message") {
    Bench bench;
    bench.switch_on();
    BurnerReport& report = bench.live.burner;
    report.phase = BurnerPhase::SteppedAside;
    check_words(bench, report.aside, AsideCase::RoomCoolsTooFast, "stepped_aside_because");
    report.phase = BurnerPhase::Resting;
    report.pause.until_s = 60;
    check_words(bench, report.pause.reason, control::PauseReason::LowDemand, "reason");
    check_words(bench, report.pause.until_is, control::PauseUntil::TimeLimit, "until_is");
    report.pause.reason = control::PauseReason::LastBurn;
    check_words(bench, report.pause.burn_ended_by, control::BurnEnd::Thermostat, "burn_ended_by");
    check_words(bench, report.hint, BurnerHint::NoFlameReported, "hint");
    report.pause_count = 1;
    check_words(bench, report.pauses[0].end, PauseEnd::SwitchedOff, "last_end");
    check_words(bench, report.phase, BurnerPhase::SteppedAside, "phase");
}

TEST_CASE("F05: while it is off the state message is that without it, whatever the report says") {
    Bench bench;
    (void)bench.pass(10'000);
    const std::string without = bench.payload(Bench::kState);
    const std::uint32_t uptime_s = bench.live.uptime_s;
    bench.live.burner = resting();
    bench.live.burner.is_on = false;
    bench.live.burner_was_announced = true;
    const auto text =
        mqtt::write_state(bench.id, bench.settings, bench.live, false, mqtt::MqttDeviations{}, bench.buffer);
    REQUIRE(text.has_value());
    CHECK(bench.live.uptime_s == uptime_s);
    CHECK(json::parse(std::string(*text)).members().size() == json::parse(without).members().size() - 1);  // restart
    CHECK(text->find(Bench::kObject) == std::string_view::npos);
}

TEST_CASE("F05: the longest object fits into the message with the longest everything else") {
    Bench bench;
    bench.switch_on();
    BurnerReport& report = bench.live.burner;
    report = resting();
    report.hint = BurnerHint::TargetRaisedOften;
    report.pause_count = 1;
    report.pauses[0] = {.held_minutes = 65'535, .end = PauseEnd::EnoughDemand};
    report.day = {.hours = 24,
                  .pauses = 65'535,
                  .paused_minutes = 65'535,
                  .heating_starts = 65'535,
                  .burn_average_minutes = 65'535};
    report.pause.burn_minutes = 65'535;
    report.pause.burn_ended_by = control::BurnEnd::Thermostat;
    const std::size_t before = [&] {
        report.is_on = false;
        (void)bench.pass(10'000);
        return bench.payload(Bench::kState).size();
    }();
    report.is_on = true;
    (void)bench.pass(10'000);
    CHECK(bench.payload(Bench::kState).size() - before <= 464);
}

TEST_CASE("F05: a time that moves by at most 30 s stays as it was told") {
    mqtt::BurnerClock clock;
    BurnerReport report = resting();
    const mqtt::BurnerTimes first = clock.tell(report, kNoonS);
    CHECK(first.until_s == kNoonS + 3'000);
    CHECK(first.rest_until_s == kNoonS + 900);
    // Time goes on, and the two clocks do not count in the same moment.
    for (std::uint32_t s = 1; s < 600; ++s) {
        report.now_s = 5'000 + s;
        CHECK(clock.tell(report, kNoonS + s + s % 2) == first);
    }
    report.now_s = 5'000;
    for (const int move : {30, -30}) {
        report.pause.until_s = static_cast<std::uint32_t>(8'000 + move);
        CHECK(clock.tell(report, kNoonS) == first);
    }
    // Not step by step either.
    report.pause.until_s = 8'031;
    CHECK(clock.tell(report, kNoonS).until_s == kNoonS + 3'031);
    CHECK(clock.tell(report, kNoonS).rest_until_s == kNoonS + 900);
    report.pause.until_s = 8'000;
    CHECK(clock.tell(report, kNoonS).until_s == kNoonS + 3'000);
    // The clock was wrong and is corrected.
    CHECK(clock.tell(report, kNoonS + 3'600).until_s == kNoonS + 6'600);
}

TEST_CASE("F05: without a clock, without a pause and after it there is no time; the next pause has its own") {
    mqtt::BurnerClock clock;
    BurnerReport report = resting();
    CHECK(clock.tell(report, std::nullopt) == mqtt::BurnerTimes{});
    CHECK(clock.tell(report, kNoonS).until_s == kNoonS + 3'000);  // the clock has come during the pause
    report.phase = BurnerPhase::Waiting;
    CHECK(clock.tell(report, kNoonS).until_s == kNoonS + 3'000);
    CHECK_FALSE(clock.tell(report, kNoonS).rest_until_s.has_value());
    for (const BurnerPhase phase : {BurnerPhase::Ready, BurnerPhase::SteppedAside}) {
        report.phase = BurnerPhase::Waiting;
        CHECK(clock.tell(report, kNoonS).until_s.has_value());
        report.phase = phase;
        CHECK(clock.tell(report, kNoonS) == mqtt::BurnerTimes{});
    }
    report.phase = BurnerPhase::Waiting;
    report.pause.until_s += 10;
    CHECK(clock.tell(report, kNoonS).until_s == kNoonS + 3'010);
    report.is_on = false;
    CHECK(clock.tell(report, kNoonS) == mqtt::BurnerTimes{});
}

TEST_CASE("F05: times are written as UTC, over a leap day and the end of a year") {
    struct Row {
        std::int64_t unix_s;
        const char* text;
    };
    for (const Row& row :
         {Row{1'798'761'599, "2026-12-31T23:59:59+00:00"}, Row{1'798'761'600, "2027-01-01T00:00:00+00:00"},
          Row{1'835'395'200, "2028-02-29T00:00:00+00:00"}, Row{1'835'481'600, "2028-03-01T00:00:00+00:00"},
          Row{4'107'542'400, "2100-03-01T00:00:00+00:00"}}) {
        Bench bench;
        bench.switch_on();
        bench.live.burner_times.until_s = row.unix_s;
        CHECK(bench.object()["until"].text() == row.text);
    }
}

}  // namespace
