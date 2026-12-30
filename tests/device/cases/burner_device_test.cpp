// Burner protection (docs/features/F05-burner-protection.md) in the whole application: nothing of it anywhere while it
// is off, and its way from the control to screen and log while it is on.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "boiler_part.h"
#include "cases/boiler_bench.h"
#include "cases/crash_starts.h"
#include "cases/trace_lines.h"
#include "json_printer.h"
#include "ot3/board/time.h"
#include "ot3/mqtt_state.h"
#include "ot3/network/unit.h"
#include "scenarios.h"
#include "settings_part.h"
#include "state_answers.h"

namespace {

using ot3::control::BurnerReport;
using ot3::device_test::between;
using ot3::device_test::BoilerBench;
using ot3::device_test::count;
using ot3::device_test::line_with;
using ot3::device_test::Lines;
using ot3::device_test::run_application;
using ot3::device_test::words_with_id;
using ot3::sim::Board;
using ot3::sim::Bytes;
using ot3::sim::FlashEntry;
namespace network = ot3::network;

constexpr std::int64_t kNoonS = 1'798'632'000;  // 2026-12-30 12:00:00 UTC
constexpr std::uint8_t kStatus = 0;
constexpr std::uint8_t kFlowTarget = 1;
constexpr std::uint32_t kDemandMs = 30'000;
constexpr std::uint32_t kWarmEnoughMs = 175'000;  // the control ends the burn, over 2 min after it has begun
constexpr std::uint32_t kLittleDemandMs = 240'000;
constexpr std::uint32_t kHeldBackMs = 270'000;  // from here to kRoomCoolsMs nothing but the rest keeps heating off
constexpr std::uint32_t kRoomCoolsMs = 600'000;
constexpr std::uint32_t kFirstVisitMs = 20'000;
constexpr std::uint32_t kVisitEveryMs = 60'000;
constexpr std::uint32_t kRunMs = 720'000;
constexpr const char* kItsCode = "burner_code";  // protection_passes.cpp
constexpr const char* kItsRules = R"("burner_code", "part": "rules")";
constexpr const char* kItsDiary = R"("burner_code", "part": "diary")";
constexpr const char* kItsReport = R"("burner_code", "part": "report")";
constexpr const char* kItsLog = R"("burner_code", "part": "log")";

FlashEntry number(float value) {
    const auto bytes = std::bit_cast<std::array<std::uint8_t, sizeof value>>(value);
    return {.type = 'x', .content = Bytes(bytes.begin(), bytes.end())};
}

FlashEntry byte(std::uint8_t value) {
    return {.type = 'b', .content = {value}};
}

/// What the page and the broker are told, without the time. For the trace.
void note_answers(network::Unit& unit) {
    using Writer = void (*)(network::JsonPrinter&, const ot3::settings::Settings&, const network::Readings&);
    static std::array<char, 16'384> buffer;
    const auto readings = std::make_unique<network::Readings>();
    const auto live = std::make_unique<ot3::mqtt::LiveValues>();
    const auto note = [](const char* name, std::optional<std::string_view> written) {
        std::string text(written.value_or("too long"));
        std::erase_if(text, [](char character) { return character == '\r' || character == '\n' || character == ' '; });
        ot3::sim::Kernel::current().record(name, {{"text", text}});
    };
    static_cast<void>(unit.in_main_loop([&](network::MainLoop& main) {
        main.read(*readings);
        main.read(*live);
        readings->uptime_s = 0;
        readings->local_time = "";  // that of this computer
        live->uptime_s = 0;
        for (const auto& [name, write] :
             {std::pair<const char*, Writer>{"last_pauses", network::write_burner_protection},
              {"system_status", network::write_system_status}}) {
            network::JsonPrinter json(buffer);
            json.open_object();
            write(json, main.settings(), *readings);
            json.close_object();
            note(name, json.result());
        }
        note("state_message", ot3::mqtt::write_state(ot3::mqtt::DeviceId(ot3::mqtt::MacAddress{2, 0, 0, 0, 0, 1}),
                                                     main.settings(), *live, false, {}, buffer));
    }));
}

struct Run {
    Lines trace;
    Lines log;
};

/// A room that is warm enough, then 0.2 K below its target, so that the PID asks for little more than its floor. The
/// burner lights and warms the room up, for a short burn. Then the room is 0.08 K below its target, and later 4 K.
/// `crashes`: so many starts in a row have ended early before this one.
Run run_mild_room(const std::map<std::string, FlashEntry>& stored, std::uint32_t crashes = 0) {
    const std::filesystem::path log_file =
        std::filesystem::temp_directory_path() / ("ot3-log-" + std::to_string(getpid()));
    Run run;
    run.trace = run_application(
        [&](Board& board) {
            REQUIRE(std::freopen(log_file.c_str(), "w", stdout) != nullptr);
            REQUIRE(std::setvbuf(stdout, nullptr, _IOLBF, BUFSIZ) == 0);
            if (crashes != 0) {
                ot3::device_test::crash(board, crashes);
            }
            board.connect_aht20(21.3F);
            board.set_clock(kNoonS);
            board.set_boiler_value_while_heating(kStatus, 0x000A);  // it heats, with a flame
            board.kernel().at(kDemandMs, [&board] { board.connect_aht20(20.8F); });
            board.kernel().at(kWarmEnoughMs, [&board] { board.connect_aht20(21.3F); });
            board.kernel().at(kLittleDemandMs, [&board] { board.connect_aht20(20.92F); });
            board.set_visitor([next_ms = kFirstVisitMs](network::Unit& unit) mutable {
                if (ot3::board::now_ms() >= next_ms) {
                    next_ms += kVisitEveryMs;
                    note_answers(unit);
                }
            });
            board.kernel().at(kRoomCoolsMs, [&board] { board.connect_aht20(17.0F); });
            auto& settings = board.flash_namespace("ot-thermostat");
            settings["chMode"] = {.type = 's', .content = {'h', 'e', 'a', 't', 0}};
            settings["HeatingAlgo"] = byte(0);
            settings["roomSp"] = number(21.0F);
            settings["pidKp"] = number(5.0F);  // low, so that it asks for little
            settings["roomTempFilter"] = number(1.0F);
            auto& ours = board.flash_namespace("nvs1/ot3");
            ours["pidFloor"] = number(37.0F);
            ours.insert(stored.begin(), stored.end());
        },
        kRunMs);
    std::ifstream file(log_file);
    for (std::string line; std::getline(file, line);) {
        run.log.push_back(line);
    }
    std::filesystem::remove(log_file);
    return run;
}

Lines burner_lines(const Lines& log) {
    Lines found;
    std::ranges::copy_if(log, std::back_inserter(found),
                         [](const std::string& line) { return line.find("urner") != std::string::npos; });
    return found;
}

/// More than the floor of 37.0, but less than with a room 0.3 K too cool (5 more for each K). In f8.8.
bool asks_for_little(std::uint32_t word) {
    constexpr std::uint32_t kFloor = 0x2500;
    constexpr std::uint32_t kTooCool = 0x2680;
    const std::uint32_t flow = word & 0xFFFFU;
    return flow > kFloor && flow < kTooCool;
}

/// The flow targets that go to the boiler while only the rest can keep heating off.
std::vector<std::uint32_t> flow_while_held_back(const Run& run) {
    std::vector<std::uint32_t> found = words_with_id(between(run.trace, kHeldBackMs, kRoomCoolsMs), kFlowTarget);
    REQUIRE(found.size() > 100);
    return found;
}

/// Everything that goes to the flash, with its time.
Lines writes(const Lines& trace) {
    Lines found;
    std::ranges::copy_if(trace, std::back_inserter(found),
                         [](const std::string& line) { return line.find(R"("call": "nvs_)") != std::string::npos; });
    return found;
}

/// The first line in which they differ; empty if there is none.
std::string first_difference(const Lines& expected, const Lines& found) {
    const auto [a, b] = std::ranges::mismatch(expected, found);
    if (a == expected.end() && b == found.end()) {
        return {};
    }
    return "expected: " + (a == expected.end() ? "the end" : *a) + "\nfound:    " + (b == found.end() ? "the end" : *b);
}

/// The answers of this name, one for each visit.
Lines answers(const Lines& trace, const std::string& name) {
    Lines found;
    std::ranges::copy_if(trace, std::back_inserter(found), [&](const std::string& line) {
        return line.find("\"call\": \"" + name + '"') != std::string::npos;
    });
    return found;
}

bool has(const std::string& answer, std::string_view text) {
    return answer.find(text) != std::string::npos;
}

/// The whole number of this field.
long number_of(const std::string& answer, const std::string& key) {
    const std::size_t found = answer.find('"' + key + "\":");
    REQUIRE(found != std::string::npos);
    return std::stol(answer.substr(found + key.size() + 3));
}

}  // namespace

TEST_CASE("F05 off: every call of the unit is the same as without its settings, whatever their numbers are") {
    const Run without = run_mild_room({});
    const Run off = run_mild_room({{"burnerProt", byte(0)}, {"bpRest", byte(45)}, {"bpLimit", number(0.5F)}});
    CHECK(first_difference(without.trace, off.trace) == "");
    CHECK(off.log == without.log);
    CHECK(burner_lines(without.log).empty());
    CHECK(count(off.trace, kItsRules) == 0);
    CHECK(count(off.trace, kItsLog) > 0);
    CHECK(count(off.trace, kItsDiary) > 0);  // so that the page has the last day at once when it is switched on
    // Its own answer has the starts of the last 24 hours, to compare with, and nothing else.
    const Lines day = answers(off.trace, "last_pauses");
    REQUIRE(day.size() == 12);
    CHECK(std::ranges::all_of(
        day, [](const std::string& answer) { return has(answer, R"("{"day":{"hours":0,"heating_starts":0}}")"); }));
    CHECK(std::ranges::none_of(off.trace, [](const std::string& line) { return has(line, "burnerProtectionNow"); }));
    // The room is one in which it would act:
    CHECK(std::ranges::all_of(flow_while_held_back(without), asks_for_little));
}

TEST_CASE("F05 on, but a reduced start: its code does not run at all, and all is as if it were off (decision 68)") {
    std::uint32_t crashes = 0;
    SUBCASE("first step") {
        crashes = 5;
    }
    SUBCASE("second step, without network") {
        crashes = 6;
    }
    const Run off = run_mild_room({}, crashes);
    const Run on = run_mild_room({{"burnerProt", byte(3)}}, crashes);
    CHECK(count(on.trace, "start_mqtt") == 0);  // it is a reduced one
    CHECK(line_with(on.trace, kItsCode) == "");
    CHECK(writes(on.trace) == writes(off.trace));  // its settings stay for the next normal start
    CHECK(burner_lines(on.log).empty());
    CHECK(words_with_id(on.trace, kFlowTarget) == words_with_id(off.trace, kFlowTarget));
    CHECK(std::ranges::all_of(flow_while_held_back(on), asks_for_little));  // in a normal start it holds these back
}

TEST_CASE("F05 on: before the main loop its code runs in a normal start, but not in a reduced one (decision 68)") {
    // The task `OT` begins with the stored settings while the main task still waits, here for the screen.
    const auto without_main_loop = [](std::uint32_t crashes) {
        Lines trace = run_application(
            [=](Board& board) {
                if (crashes != 0) {
                    ot3::device_test::crash(board, crashes);
                }
                board.flash_namespace("nvs1/ot3")["burnerProt"] = byte(3);
                board.hang_task("Display Setup");
            },
            10'000);
        CHECK_FALSE(ot3::device_test::words_to_boiler(trace).empty());
        return trace;
    };
    const Lines normal = without_main_loop(0);
    CHECK(count(normal, kItsRules) > 0);
    CHECK(count(normal, kItsDiary) > 0);
    CHECK(count(normal, kItsReport) > 0);
    CHECK(line_with(without_main_loop(5), kItsCode) == "");
    CHECK(line_with(without_main_loop(6), kItsCode) == "");
}

TEST_CASE("F05 on: the pause reaches boiler, screen and log, and writes nothing but the mark for the broker, once") {
    const Run off = run_mild_room({});
    const Run on = run_mild_room({{"burnerProt", byte(3)}});
    const Lines told = burner_lines(on.log);
    REQUIRE(told.size() == 2);
    CAPTURE(told[1]);
    CHECK(told[0] ==
          "I burner: Burner protection: heating rests, at most 60 min (last burn 2 min, ended by the thermostat)");
    CHECK(told[1].starts_with("I burner: Burner protection: heating again after "));
    CHECK(told[1].ends_with(" min (room too cool)"));
    constexpr std::uint32_t kNoHeating = 0x0A00;
    CHECK(std::ranges::all_of(flow_while_held_back(on),
                              [](std::uint32_t word) { return (word & 0xFFFFU) == kNoHeating; }));
    Lines written = writes(on.trace);
    const auto mark = std::ranges::find_if(written, [](const std::string& line) { return has(line, "burnerTold"); });
    REQUIRE(std::distance(mark, written.end()) >= 2);
    CHECK(has(mark[1], "nvs_commit"));
    written.erase(mark, mark + 2);
    CHECK(written == writes(off.trace));
    CHECK(words_with_id(on.trace, kFlowTarget) != words_with_id(off.trace, kFlowTarget));
    CHECK(count(on.trace, "draws_with_a_mutex") == 0);
}

TEST_CASE("F05 on: the page is told of the pause while it lasts, and lists it afterwards") {
    const Run on = run_mild_room({{"burnerProt", byte(3)}});
    const Lines status = answers(on.trace, "system_status");
    const Lines pauses = answers(on.trace, "last_pauses");
    REQUIRE(status.size() == 12);
    REQUIRE(pauses.size() == 12);
    // In at 20 s and then every minute; the pause begins at about 248 s, the room is too cool after 600 s.
    CHECK(has(status[4], R"("burnerProtectionNow":{"phase":"ready"})"));
    CHECK(has(pauses[4], R"({"now":{"phase":"ready"},"day":{"hours":0,)"));
    CHECK(has(pauses[4], R"("events":[]})"));
    for (std::size_t visit = 5; visit < 10; ++visit) {
        CAPTURE(status[visit]);
        const std::size_t start = status[visit].find(R"("burnerProtectionNow":{"phase":"resting","since_s":)");
        REQUIRE(start != std::string::npos);
        const std::string now = status[visit].substr(start + std::string_view(R"("burnerProtectionNow":)").size());
        const std::string pause = now.substr(0, now.find('}') + 1);
        // The PID asks for less than the margin of "Few starts", so more waiting may follow the rest: 60 min at most.
        CHECK(number_of(pause, "since_s") + number_of(pause, "until_left_s") == 3'600);
        CHECK(has(pause, R"("until_is":"timelimit",)"));
        CHECK(has(pause, R"("reason":"lastburn","burn_minutes":2,"burn_ended_by":"thermostat",)"));
        // Rest of 40 min since the flame went out, which was before the pause.
        CHECK(number_of(pause, "since_s") + number_of(pause, "rest_left_s") < 2'400);
        CHECK(has(pause, R"("starts_at_c":40,"room_limit_c":20.8})"));  // floor + 3 K, target - 0.15 K
        CHECK(number_of(pause, "asks_c") == 37);
        CHECK(has(pauses[visit], R"({"now":)" + pause));  // both answers say the same
    }
    CHECK(has(status[11], R"("burnerProtectionNow":{"phase":"ready"})"));
    CHECK(has(pauses[11], R"("held_minutes":6,"reason":"lastburn","burn_minutes":2,"burn_ended_by":"thermostat",)"));
    CHECK(has(pauses[11], R"("starts_at_c":40,"end":"roomtoocool"}]})"));
}

TEST_CASE("F05 on: the broker is told the same of the pause as the page") {
    const Run on = run_mild_room({{"burnerProt", byte(3)}});
    const Lines states = answers(on.trace, "state_message");
    REQUIRE(states.size() == 12);
    CHECK(has(states[4], R"("burnerProtectionNow":{"phase":"ready","until":null,"rest_until":null,"hours":0,)"));
    for (std::size_t visit = 5; visit < 10; ++visit) {
        CAPTURE(states[visit]);
        // It began at about 248 s and lasts 60 min at most.
        CHECK(has(states[visit], R"("burnerProtectionNow":{"phase":"resting","until":"2026-12-30T13:04:)"));
        CHECK(has(states[visit], R"("until_is":"timelimit","reason":"lastburn","burn_minutes":2,)"));
        CHECK(has(states[visit], R"("starts_at_c":40,"room_limit_c":20.8,)"));
        CHECK(states[visit].substr(states[visit].find("burnerProtectionNow")) ==
              states[5].substr(states[5].find("burnerProtectionNow")));  // nothing in it runs
    }
    CHECK(has(states[11], R"("burnerProtectionNow":{"phase":"ready",)"));
    CHECK(has(states[11], R"("last_end":"roomtoocool","last_minutes":6,)"));
}
