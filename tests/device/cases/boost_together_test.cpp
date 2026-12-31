// The adjustable Boost (F07) together with the other functions, in the whole device program: the list "Interactions to
// test" of docs/features/F07-configurable-boost.md. Boost is asked for as Home Assistant does it (F09), without values
// of its own. The room has 19 degrees all the time; noon is at the start of the program.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "cases/long_run.h"

namespace {

using ot3::device_test::all_of;
using ot3::device_test::asked_for;
using ot3::device_test::kBuiltin;
using ot3::device_test::kHybrid;
using ot3::device_test::kMondayNoonS;
using ot3::device_test::kPid;
using ot3::device_test::Lines;
using ot3::device_test::note_values;
using ot3::device_test::prepare_heating;
using ot3::device_test::run_application;
using ot3::device_test::send_command;
using ot3::device_test::Visits;
using ot3::settings::Id;
using ot3::settings::Settings;
using ot3::sim::Board;
using Texts = std::vector<std::string>;

constexpr double kMinuteMs = 60'000;
constexpr const char* kBoost = R"({"mode":"boost"})";
constexpr const char* kAway = R"({"mode":"away"})";
constexpr const char* kVacation = R"({"mode":"vacation"})";
constexpr const char* kEnd = R"({"mode":"off"})";

/// What the flash storage holds, noted in the trace, because the program runs in a process of its own.
constexpr std::array kNamespaces = {"ot-thermostat", "ot-hold", "nvs1/ot3"};
using Stored = std::map<std::string, Board::Namespace>;

void note_storage(Board& board) {
    for (const char* const name : kNamespaces) {
        for (const auto& [key, entry] : board.flash_namespace(name)) {
            board.kernel().record("stored", {{"place", std::string(name)},
                                             {"entry", key},
                                             {"type", std::string(1, entry.type)},
                                             {"content", ot3::sim::hex(entry.content)}});
        }
    }
}

[[nodiscard]] Stored storage_in(const Lines& trace) {
    const auto field = [](const std::string& line, const std::string& name) {
        const std::string start = '"' + name + "\": \"";
        const std::size_t from = line.find(start) + start.size();
        return line.substr(from, line.find('"', from) - from);
    };
    Stored all;
    for (const std::string& line : trace) {
        if (line.find(R"("call": "stored")") == std::string::npos) {
            continue;
        }
        ot3::sim::FlashEntry entry{.type = field(line, "type").at(0), .content = {}};
        const std::string content = field(line, "content");
        for (std::size_t at = 0; at + 1 < content.size(); at += 2) {
            entry.content.push_back(static_cast<std::uint8_t>(std::stoul(content.substr(at, 2), nullptr, 16)));
        }
        all[field(line, "place")][field(line, "entry")] = entry;
    }
    return all;
}

/// What the program does in a time after noon: what page and Home Assistant show at every minute, and the words to the
/// boiler.
struct Seen {
    int first_minute = 0;
    Lines trace;
    Texts targets;  ///< "21.0 boost", from the minute after the first one on

    [[nodiscard]] std::string at(int minute) const {
        return targets.at(static_cast<std::size_t>(minute - first_minute - 1));
    }
    /// The minutes from one to the other, both of them included, if they are all the same; else the first that differs.
    [[nodiscard]] std::string all(int from_minute, int to_minute) const {
        const std::string first = at(from_minute);
        for (int minute = from_minute; minute <= to_minute; ++minute) {
            if (at(minute) != first) {
                return std::to_string(minute) + ": " + at(minute) + " after " + first;
            }
        }
        return first;
    }
    [[nodiscard]] std::string heating(int from_minute, int to_minute) const {
        return asked_for(trace, (from_minute - first_minute) * kMinuteMs, (to_minute - first_minute) * kMinuteMs);
    }
};

/// A part of the day. Boost is 3 K for 15 minutes, the target 19.5.
class Day {
public:
    explicit Day(std::uint8_t algorithm = kPid) : algorithm_(algorithm) {}

    /// As the page does it, in the first seconds.
    Day& with(const std::function<void(Settings&)>& change) {
        first_settings_.push_back(change);
        return *this;
    }
    Day& save(double minute, const std::string& settings) { return add(minute, send_command("config", settings)); }
    Day& hold(double minute, const std::string& body) { return add(minute, send_command("hold", body)); }
    Day& target(double minute, const std::string& value) {
        return add(minute, send_command("targetTemperature", value));
    }

    /// Not from noon on: it starts at `from_minute` with what the flash storage held then.
    [[nodiscard]] Seen run(int to_minute, int from_minute = 0, const Stored& stored = {}) const {
        std::vector<Order> orders = orders_;
        for (int minute = from_minute + 1; minute < to_minute; ++minute) {
            orders.push_back({.minute = minute + 0.01, .job = note_values});
        }
        std::ranges::stable_sort(orders, {}, &Order::minute);
        const Lines trace = run_application(
            [&](Board& board) {
                prepare_heating(board, algorithm_, kBuiltin);
                board.set_clock(kMondayNoonS + (from_minute * 60));
                for (const auto& [name, entries] : stored) {
                    board.flash_namespace(name) = entries;
                }
                board.kernel().at(((to_minute - from_minute) * kMinuteMs) - 1'000, [&board] { note_storage(board); });
                Visits visits;
                if (from_minute == 0) {
                    visits.at(5'000, [first = first_settings_](ot3::network::Unit& unit) {
                        static_cast<void>(unit.in_main_loop([&](ot3::network::MainLoop& main) {
                            set_up(main.settings());
                            for (const auto& change : first) {
                                change(main.settings());
                            }
                        }));
                    });
                }
                for (const Order& order : orders) {
                    if (order.minute >= from_minute) {
                        visits.at((order.minute - from_minute) * kMinuteMs, order.job);
                    }
                }
                visits.add_to(board);
            },
            static_cast<std::uint32_t>((to_minute - from_minute) * 60'000));
        return {.first_minute = from_minute, .trace = trace, .targets = shown_in(trace)};
    }

private:
    struct Order {
        double minute = 0;
        Visits::Job job;
    };

    static void set_up(Settings& settings) {
        settings.set<Id::BoostDelta>(3.0F);
        settings.set<Id::BoostMinutes>(15);
        settings.set<Id::RoomSp>(19.5F);
        settings.set<Id::OptStart>(false);
        static_cast<void>(settings.set(Id::Tz, "UTC0"));
    }
    Day& add(double minute, Visits::Job job) {
        orders_.push_back({.minute = minute, .job = std::move(job)});
        return *this;
    }
    /// Page and Home Assistant show the same, or it says so.
    [[nodiscard]] static Texts shown_in(const Lines& trace) {
        const Texts page = all_of(trace, "c_target");
        const Texts home_assistant = all_of(trace, "targetTemperature");
        const Texts modes = all_of(trace, "holdMode");
        REQUIRE(page.size() == modes.size());
        REQUIRE(home_assistant.size() == modes.size());
        Texts all;
        for (std::size_t i = 0; i < modes.size(); ++i) {
            const auto plain = [](std::string text) {
                std::erase(text, '"');
                return text;
            };
            const std::string target = plain(page[i]);
            const bool is_same = std::stof(target) == std::stof(plain(home_assistant[i]));
            all.push_back(target + ' ' + plain(modes[i]) + (is_same ? "" : ", Home Assistant " + home_assistant[i]));
        }
        return all;
    }

    std::uint8_t algorithm_;
    std::vector<std::function<void(Settings&)>> first_settings_;
    std::vector<Order> orders_;
};

/// Switches the schedule on, with these points on Monday.
std::function<void(Settings&)> schedule(const std::string& points) {
    return [points](Settings& settings) {
        static_cast<void>(settings.set(Id::Schedule, R"({"mo":[)" + points + "]}"));
        settings.set<Id::ScheduleEn>(true);
    };
}

}  // namespace

TEST_CASE("F07 and the schedule: a point during a boost waits for its end, the next one comes in time") {
    const Seen seen = Day()
                          .with(schedule(R"({"t":"06:00","v":19.5},{"t":"12:10","v":17},{"t":"12:25","v":20})"))
                          .hold(5, kBoost)
                          .run(35);
    CHECK(seen.all(1, 4) == "19.5 off");
    CHECK(seen.all(6, 19) == "22.5 boost");
    CHECK(seen.heating(12, 19) == "heat");
    CHECK(seen.all(21, 24) == "17.0 off");
    CHECK(seen.heating(22, 25) == "no heat");
    CHECK(seen.all(26, 34) == "20.0 off");
    CHECK(seen.heating(27, 34) == "heat");
}

TEST_CASE("F07 and the early start of the schedule: it waits for the end of a boost") {
    // 2 K, 30 min per K, 5 degrees outside (spec 03b, 4.6: 30 x 2 x 1.24 = 74.4 min): the point of 13:24 begins at
    // 12:09:36, in the middle of the boost. Its target is above that of the boost, else there would be no early start.
    const Seen seen = Day()
                          .with(schedule(R"({"t":"06:00","v":19.5},{"t":"13:24","v":21})"))
                          .with([](Settings& settings) {
                              settings.set<Id::OptStart>(true);
                              settings.set<Id::BoostDelta>(1.0F);
                          })
                          .hold(5, kBoost)
                          .run(35);
    CHECK(seen.all(1, 4) == "19.5 off");
    CHECK(seen.all(6, 19) == "20.5 boost");
    CHECK(seen.all(21, 34) == "21.0 off");
}

TEST_CASE("F07 on top of Away and Vacation: warmer than the target from before them, and that comes back") {
    for (const auto& [body, shown] :
         {std::pair(std::string(kAway), "16.0 away"), std::pair(std::string(kVacation), "10.0 vacation")}) {
        CAPTURE(body);
        const Seen seen = Day().hold(3, body).hold(8, kBoost).run(35);
        CHECK(seen.all(4, 7) == shown);
        CHECK(seen.heating(5, 8) == "no heat");
        CHECK(seen.all(9, 22) == "22.5 boost");
        CHECK(seen.heating(10, 22) == "heat");
        CHECK(seen.all(24, 34) == "19.5 off");
    }
}

TEST_CASE("F07: Away and Vacation during a boost end it, and its end does not come any more") {
    for (const auto& [body, shown] :
         {std::pair(std::string(kAway), "16.0 away"), std::pair(std::string(kVacation), "10.0 vacation")}) {
        CAPTURE(body);
        const Seen seen = Day().hold(3, kBoost).hold(8, body).hold(30, kEnd).run(35);
        CHECK(seen.all(4, 7) == "22.5 boost");
        CHECK(seen.all(9, 29) == shown);
        CHECK(seen.heating(11, 30) == "no heat");
        CHECK(seen.all(31, 34) == "19.5 off");
    }
}

TEST_CASE("F07: a hold with values of its own, a second boost and a new target during a boost") {
    const Seen seen = Day()
                          .hold(3, R"({"mode":"boost","temp":20.5,"minutes":5})")
                          .hold(5, R"({"mode":"boost","minutes":15})")  // counts from 19.5, not from 20.5
                          .hold(10, kBoost)  // an automation that asks again changes nothing while one runs (F09)
                          .target(30, "20")
                          .hold(32, kBoost)
                          .target(35, "18")
                          .run(55);
    CHECK(seen.at(4) == "20.5 boost");
    CHECK(seen.all(6, 19) == "22.5 boost");
    CHECK(seen.all(21, 29) == "19.5 off");
    CHECK(seen.at(31) == "20.0 off");
    CHECK(seen.all(33, 34) == "23.0 boost");
    CHECK(seen.all(36, 54) == "18.0 off");
}

TEST_CASE("F07 with Hybrid: a boost heats a room that is warm enough, and its end ends that") {
    const Seen seen =
        Day(kHybrid).with([](Settings& settings) { settings.set<Id::RoomSp>(18.0F); }).hold(10, kBoost).run(60);
    CHECK(seen.all(1, 9) == "18.0 off");
    CHECK(seen.heating(3, 10) == "no heat");
    CHECK(seen.all(11, 24) == "21.0 boost");
    CHECK(seen.heating(15, 24) == "heat");
    CHECK(seen.all(26, 59) == "18.0 off");
    CHECK(seen.heating(35, 59) == "no heat");
}

TEST_CASE("F07: changed settings act from the next boost on") {
    const Seen seen = Day().hold(3, kBoost).save(8, R"({"boostDelta":0.5,"boostMinutes":30})").hold(25, kBoost).run(65);
    CHECK(seen.all(4, 17) == "22.5 boost");
    CHECK(seen.all(19, 24) == "19.5 off");
    CHECK(seen.all(26, 54) == "20.0 boost");
    CHECK(seen.all(56, 64) == "19.5 off");
}

TEST_CASE("F07 near the upper limit of the room") {
    const auto highest = [](std::uint8_t limit_c) {
        return [limit_c](Settings& settings) { settings.set<Id::RoomSpMax>(limit_c); };
    };
    SUBCASE("the boost ends at the limit, and the target from before it comes back") {
        const Seen seen = Day().with(highest(21)).hold(3, kBoost).run(30);
        CHECK(seen.all(4, 17) == "21.0 boost");
        CHECK(seen.all(19, 29) == "19.5 off");
    }
    SUBCASE("the target is the limit already") {
        const Seen seen = Day()
                              .with(highest(21))
                              .with([](Settings& settings) { settings.set<Id::RoomSp>(21.0F); })
                              .hold(3, kBoost)
                              .run(30);
        CHECK(seen.all(4, 17) == "21.0 boost");
        CHECK(seen.all(19, 29) == "21.0 off");
    }
    SUBCASE("the limit is lowered during the boost") {
        const Seen seen = Day().hold(3, kBoost).save(8, R"({"roomSpMax":20})").run(30);
        CHECK(seen.all(4, 7) == "22.5 boost");
        CHECK(seen.all(9, 17) == "20.0 boost");
        CHECK(seen.all(19, 29) == "19.5 off");
    }
}

TEST_CASE("F07: a power cut during a boost that was asked for with other settings") {
    const Day day = Day()
                        .with(schedule(R"({"t":"06:00","v":19.5},{"t":"12:14","v":17})"))
                        .hold(3, kBoost)
                        .save(6, R"({"boostDelta":0.5,"boostMinutes":60})");
    const Seen before = day.run(10);
    CHECK(before.all(4, 9) == "22.5 boost");
    SUBCASE("back before its end: it goes on, ends at 12:18, and the point of 12:14 counts") {
        const Seen after = day.run(40, 11, storage_in(before.trace));
        CHECK(after.all(12, 17) == "22.5 boost");
        CHECK(after.heating(13, 17) == "heat");
        CHECK(after.all(19, 39) == "17.0 off");
        CHECK(after.heating(20, 39) == "no heat");
    }
    SUBCASE("back after its end: no boost any more") {
        const Seen after = day.run(40, 25, storage_in(before.trace));
        CHECK(after.all(26, 39) == "17.0 off");
        CHECK(after.heating(27, 39) == "no heat");
    }
}
