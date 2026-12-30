#include "ot3/schedule.h"

#include <doctest/doctest.h>

#include <cmath>
#include <limits>
#include <string>

#include "ot3/schedule_text.h"
#include "plan_in_memory.h"
#include "settings_original.h"

namespace {

using namespace ot3::schedule;
using ot3::TimeZone;
using ot3::settings::Id;
using ot3::test::kScheduleAsTheOriginal;

constexpr std::int64_t kMondayS = 1767571200;  // 2026-01-05 00:00 UTC
constexpr std::int64_t kHour = 3600;
constexpr std::int64_t kDay = 86400;
constexpr const char* kMondayAt8 = R"({"mo":[{"t":"08:00","v":18}]})";

/// The original behaviour, for the corrections see schedule_fixes_test.cpp. Time zone UTC, Monday 08:00.
struct Bench {
    explicit Bench(std::uint32_t uptime_ms = 0)
        : schedule(settings, storage, kScheduleAsTheOriginal), start_ms(uptime_ms) {
        settings.set<Id::ScheduleEn>(true);
        settings.set<Id::OptStart>(false);
        REQUIRE(settings.set(Id::Tz, "UTC0"));
    }
    /// Passes every second for so long.
    void run(std::int64_t seconds) {
        for (const std::int64_t end = second + seconds; second < end; ++second) {
            schedule.pass(settings, hold, storage,
                          {.now_ms = start_ms + static_cast<std::uint32_t>(second * 1000),
                           .unix_s = clock_s + second,
                           .room_c = 20.0F,
                           .room_known = true,
                           .on_fallback = false,
                           .is_corrected = false,
                           .outside_c = NAN});
        }
    }
    [[nodiscard]] float room_setpoint() const { return settings.get<Id::RoomSp>(); }

    void request(const char* body) {
        CHECK(hold.request(read_hold_request(body, kScheduleAsTheOriginal).request, settings, storage,
                           clock_s + second) == ot3::settings::Refusal::None);
    }

    ot3::settings::Settings settings;
    ot3::test::PlanInMemory storage;
    Hold hold{kScheduleAsTheOriginal};
    Schedule schedule;
    std::uint32_t start_ms;
    std::int64_t second = 0;
    std::int64_t clock_s = kMondayS + (8 * kHour);
};

void check_entry(DayEntries& entries, std::int32_t minute, float value_c) {
    CAPTURE(minute);
    const auto entry = entries.next_usable();
    REQUIRE(entry.has_value());
    CHECK(entry->minute == minute);
    CHECK(entry->value_c == value_c);
}

TEST_CASE("entries: what counts as a time and a value") {
    DayEntries entries(R"({"mo":[{"t":"0:0","v":1},{"t":"23:59","v":-2.5},{"t":"7","v":3},{"t":":30","v":3},
        {"t":"7:","v":3},{"t":"-7:00","v":3},{"t":"++7:00","v":3},{"t":"7 :00","v":3},{"t":" ","v":3},{"t":7,"v":3},
        {"t":"999999999999:00","v":3},{"t":"24:00","v":3},{"t":"7:60","v":3},5,null,[],
        {"t":"0007:005:9","v":1e0},{"t":"\u0038:15","v":4},{"t":" 13:00","v":5},{"t":"\t+13: +05","v":6}]})",
                       1, {});
    check_entry(entries, 0, 1.0F);
    check_entry(entries, 1439, -2.5F);
    check_entry(entries, 425, 1.0F);
    check_entry(entries, 495, 4.0F);
    check_entry(entries, 780, 5.0F);
    check_entry(entries, 785, 6.0F);
    CHECK_FALSE(entries.next_usable().has_value());
}

// The cases of the run with the original of 2026-12-30 (docs/design-decisions.md, 69): the point behind them acts.
TEST_CASE("entries: what is no list, no object, no text or no number does not count") {
    const ScheduleDeviations fixes;
    for (const char* text : {R"({"mo":"[{t:'1:00',v:1}]"})", R"({"mo":{"t":"01:00","v":1}})"}) {
        CAPTURE(text);
        CHECK_FALSE(DayEntries(text, 1, fixes).next().has_value());
        CHECK_FALSE(point_in_force(text, TimeZone(), kMondayS + (12 * kHour), fixes).has_value());
        CHECK_FALSE(next_point(text, TimeZone(), kMondayS, fixes).has_value());
    }
    for (const std::string none : {R"("{t:'01:00',v:1}")", R"(["01:00",1])", R"({"t":"01:00","v":"1"})",
                                   R"({"t":100,"v":1})", R"("{\"t\":\"01:00\",\"v\":1}")"}) {
        CAPTURE(none);
        const std::string text = R"({"mo":[)" + none + R"(,{"t":"02:00","v":2}]})";
        for (const ScheduleDeviations& either : {kScheduleAsTheOriginal, fixes}) {
            CHECK(next_point(text, TimeZone(), kMondayS, either) ==
                  Point{.unix_s = kMondayS + (2 * kHour), .value_c = 2.0F});
            CHECK(point_in_force(text, TimeZone(), kMondayS + (90 * 60), either) ==
                  Point{.unix_s = kMondayS + (2 * kHour) - (7 * 24 * kHour), .value_c = 2.0F});  // of last week
        }
    }
}

TEST_CASE("entries: those that never act are objects of the list, too, and say so") {
    DayEntries entries(R"({"mo":["x",{"t":"25:00","v":1},{"t":"06:00"},{},[],{"v":2},{"t":"07:00","v":3}]})", 1, {});
    for (const auto& [minute, is_usable] : {std::pair{Entry::kNoTime, false},
                                            {6 * 60, false},
                                            {Entry::kNoTime, false},
                                            {Entry::kNoTime, false},
                                            {7 * 60, true}}) {
        const std::optional<Entry> entry = entries.next();
        REQUIRE(entry.has_value());
        CHECK(entry->minute == minute);
        CHECK(entry->is_usable == is_usable);
    }
    CHECK_FALSE(entries.next().has_value());
}

TEST_CASE("entries: a value beyond the range of a float is infinite in the original") {
    constexpr const char* kText = R"({"mo":[{"t":"9:00","v":1e99},{"t":"10:00","v":1}]})";
    DayEntries original(kText, 1, kScheduleAsTheOriginal);
    check_entry(original, 540, std::numeric_limits<float>::infinity());
    DayEntries ours(kText, 1, {});
    check_entry(ours, 600, 1.0F);
}

TEST_CASE("an entry knows how it is written") {
    DayEntries entries(R"({"mo":[ {"t": "9:00", "v": 1.50, "x": []} ,{"t":"10:00","v":1}]})", 1, {});
    CHECK(entries.next()->written == R"({"t": "9:00", "v": 1.50, "x": []})");
    CHECK(entries.next()->written == R"({"t":"10:00","v":1})");
}

TEST_CASE("next point: this minute still counts, then the next 7 days") {
    const TimeZone utc;
    for (const ScheduleDeviations& fixes : {kScheduleAsTheOriginal, ScheduleDeviations{}}) {
        const char* text = R"({"mo":[{"t":"08:00","v":18}],"su":[{"t":"00:00","v":5}]})";
        CHECK(next_point(text, utc, kMondayS + (8 * kHour) + 59, fixes)->unix_s == kMondayS + (8 * kHour));
        CHECK(next_point(text, utc, kMondayS + (8 * kHour) + 60, fixes)->unix_s == kMondayS + (6 * kDay));
        CHECK(next_point(kMondayAt8, utc, kMondayS + (9 * kHour), fixes)->unix_s ==
              kMondayS + (7 * kDay) + (8 * kHour));
        CHECK_FALSE(next_point("{}", utc, kMondayS, fixes).has_value());
        CHECK_FALSE(next_point("", utc, kMondayS, fixes).has_value());
    }
}

TEST_CASE("point in force: up to 7 days back") {
    const TimeZone utc;
    for (const ScheduleDeviations& fixes : {kScheduleAsTheOriginal, ScheduleDeviations{}}) {
        CHECK(point_in_force(kMondayAt8, utc, kMondayS + (8 * kHour), fixes)->unix_s == kMondayS + (8 * kHour));
        CHECK(point_in_force(kMondayAt8, utc, kMondayS + (8 * kHour) - 1, fixes)->unix_s ==
              kMondayS - (7 * kDay) + (8 * kHour));
        CHECK_FALSE(point_in_force("[", utc, kMondayS, fixes).has_value());
        CHECK_FALSE(point_in_force("{}", utc, kMondayS, fixes).has_value());
    }
}

TEST_CASE("a schedule that is cut off counts as empty, what follows a complete one does not matter") {
    const TimeZone utc;
    for (const ScheduleDeviations& fixes : {kScheduleAsTheOriginal, ScheduleDeviations{}}) {
        const std::string text = kMondayAt8;
        CHECK(next_point(text, utc, kMondayS, fixes).has_value());
        CHECK(next_point(text + "x", utc, kMondayS, fixes).has_value());
        for (const std::size_t missing : {1U, 2U, 3U}) {
            const std::string cut_off = text.substr(0, text.size() - missing);
            CHECK_FALSE(next_point(cut_off, utc, kMondayS, fixes).has_value());
            CHECK_FALSE(point_in_force(cut_off, utc, kMondayS + kDay, fixes).has_value());
        }
    }
}

TEST_CASE("entries that are not in the order of their times") {
    const TimeZone utc;
    const char* text = R"({"mo":[{"t":"17:00","v":3},{"t":"08:00","v":1},{"t":"12:00","v":2},{"t":"08:00","v":4}]})";
    const std::int64_t at9 = kMondayS + (9 * kHour);
    CHECK(next_point(text, utc, kMondayS, kScheduleAsTheOriginal)->value_c == 3.0F);
    CHECK(next_point(text, utc, kMondayS, {})->value_c == 1.0F);
    CHECK(next_point(text, utc, at9, {})->value_c == 2.0F);
    CHECK(point_in_force(text, utc, at9, {})->value_c == 4.0F);
    CHECK(point_in_force(text, utc, kMondayS + (18 * kHour), kScheduleAsTheOriginal)->value_c == 4.0F);
    CHECK(point_in_force(text, utc, kMondayS + (18 * kHour), {})->value_c == 3.0F);
}

TEST_CASE("a check every 20 s, also across the wrap of the counter") {
    Bench bench(std::numeric_limits<std::uint32_t>::max() - 9999);
    REQUIRE(bench.settings.set(Id::Schedule, kMondayAt8));
    bench.run(40);
    CHECK(bench.room_setpoint() == 21.0F);
    bench.run(1);
    CHECK(bench.room_setpoint() == 18.0F);
}

TEST_CASE("a time zone that is no rule counts as UTC") {
    ot3::settings::Settings settings;
    REQUIRE(settings.set(Id::Tz, "nonsense"));
    CHECK(zone_of(settings).local_from_unix(kMondayS) == kMondayS);
    REQUIRE(settings.set(Id::Tz, "CET-1"));
    CHECK(zone_of(settings).local_from_unix(kMondayS) == kMondayS + kHour);
}

TEST_CASE("the clock counts from 2017 on") {
    constexpr std::int64_t kYear2017S = 1483228800;  // a Sunday
    for (const std::int64_t before_s : {120, 20, 0}) {
        CAPTURE(before_s);
        Bench bench;
        REQUIRE(bench.settings.set(Id::Schedule, R"({"su":[{"t":"00:00","v":15}],"sa":[{"t":"23:58","v":16}]})"));
        bench.clock_s = kYear2017S - before_s;
        bench.run(41);
        CHECK(bench.room_setpoint() == (before_s == 120 ? 21.0F : 15.0F));
    }
}

TEST_CASE("the local time decides whether the clock counts") {
    constexpr std::int64_t kYear2017S = 1483228800;
    ot3::settings::Settings settings;
    REQUIRE(settings.set(Id::Tz, "CET-1"));
    CHECK(is_year_2017_or_later(zone_of(settings), kYear2017S - kHour));
    CHECK_FALSE(is_year_2017_or_later(zone_of(settings), kYear2017S - kHour - 1));
}

TEST_CASE("checks that were missed are not made up for") {
    Bench bench;
    REQUIRE(bench.settings.set(Id::Schedule, kMondayAt8));
    bench.clock_s -= 90;
    bench.run(1);
    bench.second = 90;  // the main loop was busy so long
    bench.run(20);
    CHECK(bench.room_setpoint() == 21.0F);
    bench.run(1);
    CHECK(bench.room_setpoint() == 18.0F);
}

TEST_CASE("a text that changes while the schedule is off counts when it is on again") {
    Bench bench;
    REQUIRE(bench.settings.set(Id::Schedule, R"({"mo":[{"t":"08:01","v":18}]})"));
    bench.run(30);
    bench.settings.set<Id::ScheduleEn>(false);
    bench.run(5);
    REQUIRE(bench.settings.set(Id::Schedule, R"({"mo":[{"t":"08:10","v":19}]})"));
    bench.run(5 * 60);
    bench.settings.set<Id::ScheduleEn>(true);
    bench.run(60);
    CHECK(bench.room_setpoint() == 21.0F);  // 08:01 of the old text does not come late
    bench.run(5 * 60);
    CHECK(bench.room_setpoint() == 19.0F);
}

TEST_CASE("without a point nothing is searched until the text changes") {
    Bench bench;
    bench.run(60);
    REQUIRE(bench.settings.set(Id::Schedule, R"({"mo":[{"t":"08:02","v":18}]})"));
    bench.run(80);
    CHECK(bench.room_setpoint() == 21.0F);
    bench.run(1);
    CHECK(bench.room_setpoint() == 18.0F);
}

TEST_CASE("optimum start raises the setpoint before the point") {
    Bench bench;
    bench.clock_s = kMondayS + (7 * kHour);
    bench.settings.set<Id::OptStart>(true);
    bench.settings.set<Id::RoomSp>(17.0F);
    REQUIRE(bench.settings.set(Id::Schedule, R"({"mo":[{"t":"08:00","v":21}]})"));  // 1 K at 30 minutes per kelvin
    bench.run(kHour / 2);
    CHECK(bench.room_setpoint() == 17.0F);
    bench.run(60);
    CHECK(bench.room_setpoint() == 21.0F);
    CHECK(bench.schedule.minutes_per_k() == 30.0F);
}

TEST_CASE("after a hold the schedule searches again") {
    Bench bench;
    REQUIRE(bench.settings.set(Id::Schedule, R"({"mo":[{"t":"08:01","v":18},{"t":"08:03","v":19}]})"));
    bench.run(30);
    bench.request(R"({"mode":"away"})");
    bench.run(100);
    bench.request(R"({"mode":"off"})");
    CHECK(bench.room_setpoint() == 18.0F);  // 08:01 has passed during the hold
    bench.settings.set<Id::RoomSp>(20.0F);
    bench.run(20);
    CHECK(bench.room_setpoint() == 20.0F);
    bench.run(60);
    CHECK(bench.room_setpoint() == 19.0F);
}

}  // namespace
