#include "ot3/hold.h"

#include <doctest/doctest.h>

#include <map>
#include <string>

#include "schedule_bench.h"

namespace {

using namespace ot3::test;
using ot3::settings::Id;

struct Request {
    std::int64_t second;
    const char* body;
};

/// The requests of each case. The vector file tells them in the name only.
const std::map<std::string, std::vector<Request>>& requests() {
    static const std::map<std::string, std::vector<Request>> kRequests = {
        {"boost without values: +2 K for 60 min", {{0, R"({"mode":"boost"})"}}},
        {"boost 5 min", {{0, R"({"mode":"boost","minutes":5})"}}},
        {"boost with own temperature", {{0, R"({"mode":"boost","temp":24.26,"minutes":5})"}}},
        {"boost limited to the room maximum", {{0, R"({"mode":"boost","minutes":5})"}}},
        {"boost twice: +2 K on the original setpoint, not on the boosted one",
         {{0, R"({"mode":"boost","minutes":5})"}, {60, R"({"mode":"boost","minutes":5})"}}},
        {"away without values: 16 C, no end", {{0, R"({"mode":"away"})"}}},
        {"away below the minimum", {{0, R"({"mode":"away","temp":3})"}}},
        {"vacation without values: frost protection temperature", {{0, R"({"mode":"vacation"})"}}},
        {"vacation, frostTemp 8, minimum 7", {{0, R"({"mode":"vacation"})"}}},
        {"vacation with end", {{0, R"({"mode":"vacation","temp":10,"minutes":10})"}}},
        {"minutes above 90 days", {{0, R"({"mode":"away","minutes":200000})"}}},
        {"minutes as text or negative count as missing",
         {{0, R"({"mode":"away","minutes":"5"})"}, {0, R"({"mode":"away","minutes":-5})"}}},
        {"change from boost to away keeps the first setpoint for the end",
         {{0, R"({"mode":"boost","minutes":5})"}, {60, R"({"mode":"away","minutes":5})"}}},
        {"ended by request", {{0, R"({"mode":"away"})"}, {60, R"({"mode":"off"})"}}},
        {"off without a hold", {{0, R"({"mode":"off"})"}}},
        {"setpoint changed by the user ends the hold without going back", {{0, R"({"mode":"away"})"}}},
        {"change of 0.05 K or less does not end it", {{0, R"({"mode":"away"})"}}},
        {"cool mode: refused", {{0, R"({"mode":"boost"})"}}},
        {"change to cool ends the hold and goes back", {{0, R"({"mode":"away"})"}}},
        {"mode off: hold works", {{0, R"({"mode":"boost","minutes":1})"}}},
        {"schedule point during the hold: its value applies at the end", {{0, R"({"mode":"boost","minutes":20})"}}},
        {"no schedule point during the hold: old setpoint returns", {{0, R"({"mode":"boost","minutes":5})"}}},
        {"point during the hold but schedule off", {{0, R"({"mode":"boost","minutes":20})"}}},
        {"no clock: hold waits for the clock, then runs its full time", {{0, R"({"mode":"boost","minutes":5})"}}},
        {"no clock ever: no end", {{0, R"({"mode":"boost","minutes":5})"}}},
    };
    return kRequests;
}

/// Everything but requests that happens in a case.
const std::map<std::string, Bench::Actions>& other_actions() {
    static const std::map<std::string, Bench::Actions> kActions = {
        {"setpoint changed by the user ends the hold without going back",
         {{60, [](Bench& bench) { bench.settings.set<Id::RoomSp>(19.0F); }}}},
        {"change of 0.05 K or less does not end it",
         {{60, [](Bench& bench) { bench.settings.set<Id::RoomSp>(16.05F); }},
          {120, [](Bench& bench) { bench.settings.set<Id::RoomSp>(16.06F); }}}},
        {"change to cool ends the hold and goes back",
         {{60, [](Bench& bench) { REQUIRE(bench.settings.set(Id::ChMode, "cool")); }}}},
        {"no clock: hold waits for the clock, then runs its full time",
         {{600, [](Bench& bench) { bench.set_clock(unix_of("2026-01-05T12:00:00")); }}}},
    };
    return kActions;
}

Bench::Actions actions_of(const std::string& name) {
    const auto others = other_actions().find(name);
    Bench::Actions result = others == other_actions().end() ? Bench::Actions{} : others->second;
    for (const Request& request : requests().at(name)) {
        const std::string body = request.body;
        result.emplace(request.second, [body](Bench& bench) { bench.request_hold(body); });
    }
    return result;
}

TEST_CASE("03-hold.json: cases") {
    constexpr std::int64_t kTwoHours = 7200;
    const auto vectors = load_vectors("03-hold.json");
    REQUIRE(vectors["cases"].size() == requests().size());
    for (const auto& vector : vectors["cases"].items()) {
        const std::string& name = vector["case"].text();
        CAPTURE(name);
        FlashInMemory settings_storage;
        FlashInMemory hold_storage;
        store(settings_storage, vector["settings"]);
        const auto& start = vector["start"];
        Bench bench(settings_storage, hold_storage,
                    start.is_null() ? std::nullopt : std::optional(unix_of(start.text())));
        bench.run(kTwoHours, 1, actions_of(name));
        CHECK(bench.answer == "OK");
        check_changes(bench.changes, changes_of(vector["changes"]));
        std::map<std::string, MemoryStorage::Entry> stored;
        for (const auto& [key, entry] : vector["stored"].members()) {
            stored[key] = entry_of(entry);
        }
        CHECK(hold_storage.entries == stored);
    }
}

TEST_CASE("03-hold.json: restarts") {
    constexpr std::int64_t kTwoHours = 7200;
    const auto vectors = load_vectors("03-hold.json");
    REQUIRE(vectors["restarts"].size() == 4);
    for (const auto& vector : vectors["restarts"].items()) {
        const std::string& name = vector["case"].text();
        CAPTURE(name);
        FlashInMemory settings_storage;
        FlashInMemory hold_storage;
        settings_storage.put_text("chMode", "heat");
        Bench before(settings_storage, hold_storage, unix_of("2026-01-05T12:00:00"));
        const std::string body = to_json(vector["hold"]);
        const auto running_s = vector["seconds_until_restart"].integer<std::int64_t>();
        before.run(running_s, 1, {{0, [&body](Bench& bench) { bench.request_hold(body); }}});
        check_changes(before.changes, changes_of(vector["before"]));

        const std::int64_t restart_s = before.unix_s() + vector["seconds_off"].integer<std::int64_t>();
        const bool clock_late = name == "restart, clock comes after 100 s";
        Bench after(settings_storage, hold_storage, clock_late ? std::nullopt : std::optional(restart_s));
        CHECK(after.settings.get<Id::RoomSp>() == static_cast<float>(vector["after_restart"][0].number()));
        CHECK(static_cast<int>(after.hold.mode()) == vector["after_restart"][1].integer<int>());
        after.run(kTwoHours, 1,
                  clock_late ? Bench::Actions{{100, [&](Bench& bench) { bench.set_clock(restart_s + 100); }}}
                             : Bench::Actions{});
        check_changes(after.changes, changes_of(vector["changes"]));
    }
}

}  // namespace
