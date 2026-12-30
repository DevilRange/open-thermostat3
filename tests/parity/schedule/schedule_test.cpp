#include "ot3/schedule.h"

#include <doctest/doctest.h>

#include <map>
#include <string>

#include "ot3/settings_requests.h"
#include "schedule_bench.h"

namespace {

using namespace ot3::test;
using ot3::settings::Id;

void set_room(Bench& bench, float value_c) {
    bench.settings.set<Id::RoomSp>(value_c);
}

/// What happens during a case. The vector file tells it in the name and the note only.
const std::map<std::string, Bench::Actions>& actions() {
    static const std::map<std::string, Bench::Actions> kActions = {
        {"user change 5 s after a point is overwritten once", {{45, [](Bench& bench) { set_room(bench, 20.0F); }}}},
        {"user change 2 min after a point lasts until the next one",
         {{150, [](Bench& bench) { set_room(bench, 20.0F); }}}},
        {"empty, then filled while running",
         {{20, [](Bench& bench) { REQUIRE(bench.settings.set(Id::Schedule, kWeek)); }}}},
        {"no clock: nothing happens; clock appears later",
         {{600, [](Bench& bench) { bench.set_clock(unix_of("2026-01-05T07:59:30")); }}}},
        {"clock jumps forward over a point",
         {{60, [](Bench& bench) { bench.set_clock(unix_of("2026-01-05T09:00:00")); }}}},
        {"clock jumps back", {{60, [](Bench& bench) { bench.set_clock(unix_of("2026-01-05T07:59:00")); }}}},
        {"time zone changed while waiting: the next point keeps the old zone",
         {{60, [](Bench& bench) { REQUIRE(bench.settings.set(Id::Tz, "EET-2EEST,M3.5.0/3,M10.5.0/4")); }}}},
        {"switched off before a point and on again after it: the missed point is applied late",
         {{60, [](Bench& bench) { bench.settings.set<Id::ScheduleEn>(false); }},
          {3600, [](Bench& bench) { bench.settings.set<Id::ScheduleEn>(true); }}}},
        {"switched on in the middle of a slot", {{60, [](Bench& bench) { bench.settings.set<Id::ScheduleEn>(true); }}}},
        {"schedule replaced by /save-schedule while waiting for a later point",
         {{60,
           [](Bench& bench) {
               REQUIRE(ot3::settings::save_schedule(bench.settings, R"({"skd":{"mo":[{"t":"08:00","v":20.5}]}})",
                                                    kAsTheOriginal)
                           .refusal == ot3::settings::Refusal::None);
           }}}},
        {"schedule replaced by MQTT while waiting for a later point",
         {{60, [](Bench& bench) { REQUIRE(bench.settings.set(Id::Schedule, R"({"mo":[{"t":"08:00","v":20.5}]})")); }}}},
        {"waiting point deleted by /save-schedule",
         {{60,
           [](Bench& bench) {
               REQUIRE(bench.settings.set(Id::Schedule, R"({"mo":[{"t":"06:00","v":21.5},{"t":"17:00","v":22}]})"));
           }}}},
        {"hold over a point", {{60, [](Bench& bench) { bench.request_hold(R"({"mode":"boost","minutes":20})"); }}}},
    };
    return kActions;
}

std::string schedule_text(const ot3::json::Value& schedule) {
    if (schedule.type() == ot3::json::Value::Type::String) {
        return schedule.text() == "WEEK" ? kWeek : schedule.text();
    }
    return to_json(schedule);
}

TEST_CASE("03-schedule.json: cases") {
    const auto vectors = load_vectors("03-schedule.json");
    std::size_t with_actions = 0;
    REQUIRE(vectors["cases"].size() == 31);
    for (const auto& vector : vectors["cases"].items()) {
        const std::string& name = vector["case"].text();
        CAPTURE(name);
        FlashInMemory settings_storage;
        FlashInMemory hold_storage;
        store(settings_storage, vector["settings"]);
        const std::string schedule = schedule_text(vector["schedule"]);
        settings_storage.put_text("schedule", schedule);
        settings_storage.put_text("tz", vector["tz"].text());
        const auto& start = vector["start"];
        Bench bench(settings_storage, hold_storage,
                    start.is_null() ? std::nullopt : std::optional(unix_of(start.text())));
        const auto found = actions().find(name);
        with_actions += found == actions().end() ? 0U : 1U;
        // A case whose note tells an action must have one here.
        const bool told = vector.has("note") || name == "switched on in the middle of a slot";
        CHECK(told == (found != actions().end()));
        bench.run(vector["seconds"].integer<std::int64_t>(), vector["pass_every_s"].integer<std::int64_t>(),
                  found == actions().end() ? Bench::Actions{} : found->second);
        check_changes(bench.changes, changes_of(vector["changes"]));
    }
    CHECK(with_actions == actions().size());
}

TEST_CASE("03-schedule.json: value that applies now") {
    const auto vectors = load_vectors("03-schedule.json");
    const auto zone = ot3::TimeZone::parse(kZone);
    REQUIRE(zone.has_value());
    REQUIRE(vectors["value_that_applies_now"].size() == 12);
    for (const auto& vector : vectors["value_that_applies_now"].items()) {
        CAPTURE(vector[1].text());
        const auto point = ot3::schedule::point_in_force(schedule_text(vector[0]), *zone, unix_of(vector[1].text()),
                                                         kScheduleAsTheOriginal);
        REQUIRE(point.has_value() == !vector[2].is_null());
        if (point.has_value()) {
            CHECK(point->value_c == static_cast<float>(vector[2][0].number()));
            CHECK(local_text(point->unix_s) == vector[2][1].text());
        }
    }
}

TEST_CASE("03-schedule.json: optimum start") {
    constexpr const char* kPoint = R"({"mo":[{"t":"08:00","v":21}]})";
    const std::map<std::string, Bench::Actions> kActions = {
        {"reaches the target after 30 min", {{4500, [](Bench& bench) { bench.room_c = 20.9F; }}}},
        {"user lowers the setpoint during the early start",
         {{3600, [](Bench& bench) { bench.settings.set<Id::RoomSp>(17.0F); }}}},
        {"hold active", {{60, [](Bench& bench) { bench.request_hold(R"({"mode":"away"})"); }}}},
    };
    const auto vectors = load_vectors("03-schedule.json");
    REQUIRE(vectors["optimum_start_cases"].size() == 13);
    for (const auto& vector : vectors["optimum_start_cases"].items()) {
        const std::string& name = vector["case"].text();
        CAPTURE(name);
        FlashInMemory settings_storage;
        FlashInMemory hold_storage;
        store(settings_storage, vector["settings"]);
        settings_storage.put("scheduleEn", std::uint8_t{1});
        settings_storage.put_text("schedule", kPoint);
        Bench bench(settings_storage, hold_storage, unix_of(vector["start"].text()));
        bench.room_c = static_cast<float>(vector["room"].number());
        bench.outside_c = single_or_nan(vector["outside"]);
        CHECK(bench.schedule->minutes_per_k() == static_cast<float>(vector["rate_before"].number()));
        const auto found = kActions.find(name);
        bench.run(6000, 10, found == kActions.end() ? Bench::Actions{} : found->second);
        check_changes(bench.changes, changes_of(vector["changes"]));
        CHECK(bench.schedule->minutes_per_k() == static_cast<float>(vector["rate_after"].number()));
    }
}

}  // namespace
