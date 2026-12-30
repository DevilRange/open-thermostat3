#pragma once

#include <doctest/doctest.h>
#include <sys/resource.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "cases/trace_lines.h"
#include "commands.h"
#include "json_printer.h"
#include "live_message.h"
#include "ot3/mqtt_deviations.h"
#include "ot3/mqtt_state.h"
#include "ot3/mqtt_topics.h"
#include "ot3/network/unit.h"
#include "scenarios.h"
#include "state_answers.h"

/// The whole device program over minutes, with visits of the network, and the comparison of a run far from the wrap of
/// the millisecond counter with one across it. The program runs in a process of its own, so a CHECK inside a visit
/// would count for nothing: what the notes say is checked afterwards.
namespace ot3::device_test {

using sim::Board;

inline constexpr std::int64_t kMondayNoonS = 1'767'614'400;  // 2026-01-05 12:00 UTC
inline constexpr std::uint8_t kStatus = 0;
inline constexpr std::uint8_t kModulation = 17;
inline constexpr std::uint8_t kFlow = 25;
inline constexpr std::uint8_t kOutside = 27;
inline constexpr std::uint8_t kPid = 0;
inline constexpr std::uint8_t kHybrid = 3;
inline constexpr std::uint8_t kBuiltin = 0;
inline constexpr std::uint8_t kPushed = 1;

inline sim::Finger tap(double at_ms, std::uint16_t x, std::uint16_t y) {
    constexpr double kTapMs = 1'000;  // a dark display looks for a finger in every 7th pass only (L82)
    return {.from_ms = at_ms, .to_ms = at_ms + kTapMs, .x = x, .y = y};
}

/// What the network does, in the task `ha-mqtt`, which works every 250 ms.
class Visits {
public:
    using Job = std::function<void(network::Unit&)>;
    Visits& at(double time_ms, Job job) {
        jobs_.push_back({time_ms, std::move(job)});
        return *this;
    }
    void add_to(Board& board) const {
        board.set_visitor([&board, jobs = jobs_](network::Unit& unit) mutable {
            while (!jobs.empty() && jobs.front().time_ms <= board.kernel().now_ms()) {
                const Job job = std::move(jobs.front().job);
                jobs.erase(jobs.begin());
                job(unit);
            }
        });
    }

private:
    struct Visit {
        double time_ms;
        Job job;
    };
    std::vector<Visit> jobs_;
};

/// Everything that the page and the broker get, without the uptime, which is another one here. For the trace.
inline void note_values(network::Unit& unit) {
    const auto readings = std::make_unique<network::Readings>();
    const auto live = std::make_unique<mqtt::LiveValues>();
    static std::array<char, 16'384> buffer;
    std::string all;
    static_cast<void>(unit.in_main_loop([&](network::MainLoop& main) {
        main.read(*readings);
        main.read(*live);
        readings->uptime_s = 0;
        live->uptime_s = 0;
        for (const auto write :
             {network::write_system_status, network::write_sensor_config_state, network::write_thermostat_state,
              network::write_hybrid_state, network::write_live_state}) {
            network::JsonPrinter json(buffer);
            json.open_object();
            write(json, main.settings(), *readings);
            json.close_object();
            all += json.result().value_or("too long");
        }
        all += mqtt::write_state(mqtt::DeviceId(mqtt::MacAddress{2, 0, 0, 0, 0, 1}), main.settings(), *live, false, {},
                                 buffer)
                   .value_or("too long");
    }));
    std::erase_if(all, [](char character) { return character == '\r' || character == '\n' || character == ' '; });
    sim::Kernel::current().record("values", {{"text", all}});
}

/// A command from the user's broker, on the topic with this name.
inline Visits::Job send_command(const std::string& name, const std::string& value) {
    return [name, value](network::Unit& unit) {
        class NoCrypto final : public network::Crypto {
        public:
            void fill_with_random(std::span<std::uint8_t> /*target*/) override {}
            void start_hash() override {}
            void add_to_hash(std::span<const std::uint8_t> /*piece*/) override {}
            [[nodiscard]] network::Digest finish_hash() override { return {}; }
        } crypto;
        std::vector<char> memory(mqtt::kLongestIncoming);
        const mqtt::DeviceId id(mqtt::MacAddress{2, 0, 0, 0, 0, 1});
        network::Commands commands(unit, crypto, id, memory);
        const mqtt::Topic topic = mqtt::Topics(id, true).command(name);  // `true`: setting mqttIdTopics
        commands.take(
            {.topic = topic.view(), .payload = value, .total = value.size(), .retained = network::Retained(false)});
    };
}

/// The temperature that the user's broker sends, as in the handbook.
inline Visits::Job send_room(const std::string& value) {
    return send_command("temperature", value);
}

inline Visits::Job hold(schedule::HoldMode mode, float temperature_c, std::uint32_t minutes) {
    return [=](network::Unit& unit) {
        static_cast<void>(unit.in_main_loop([&](network::MainLoop& main) {
            static_cast<void>(main.hold({.mode = mode, .temperature_c = temperature_c, .minutes = minutes}));
        }));
    };
}

/// A room of 19 degrees with a target of 21, a boiler that lights when it is asked, and an outside sensor at it.
/// With the fault of the original (B01) the program can also run round in circles for ever. Then the run ends as a
/// crash; one over many hours needs more time than the others.
inline void prepare_heating(Board& board, std::uint8_t algorithm, std::uint8_t room_source,
                            rlim_t most_seconds_of_work = 60) {
    const rlimit limit{.rlim_cur = most_seconds_of_work, .rlim_max = most_seconds_of_work};
    REQUIRE(setrlimit(RLIMIT_CPU, &limit) == 0);
    board.set_clock(kMondayNoonS);
    board.connect_aht20(19.0F);
    board.set_boiler_value_while_heating(kStatus, 0x000A);
    board.set_boiler_value_while_heating(kModulation, 0x2800);
    board.set_boiler_value(kFlow, 0x2D80);
    board.set_boiler_value(kOutside, 0x0500);
    auto& settings = board.flash_namespace("ot-thermostat");
    settings["chMode"] = {.type = 's', .content = {'h', 'e', 'a', 't', 0}};
    settings["HeatingAlgo"] = {.type = 'b', .content = {algorithm}};
    settings["tempSource"] = {.type = 'i', .content = {room_source, 0, 0, 0}};
    settings["roomSp"] = {.type = 'x', .content = {0x00, 0x00, 0xA8, 0x41}};
}

/// With so many milliseconds left until the counter begins again.
inline Prepare started_before_the_wrap(const Prepare& prepare, double left_ms) {
    return [prepare, left_ms](Board& board) {
        constexpr double kWrapMs = 4'294'967'296.0;
        board.kernel().set_boot_time_us(static_cast<std::uint64_t>(std::llround((kWrapMs - left_ms) * 1'000.0)));
        prepare(board);
    };
}

/// The first line in which they differ; empty if there is none.
inline std::string first_difference(const Lines& expected, const Lines& found) {
    const auto [a, b] = std::ranges::mismatch(expected, found);
    if (a == expected.end() && b == found.end()) {
        return {};
    }
    return "expected: " + (a == expected.end() ? "the end" : *a) + "\nfound:    " + (b == found.end() ? "the end" : *b);
}

/// Runs it as usual and with so little time left until the counter begins again. Returns the usual trace.
inline Lines check_across_the_wrap(const Prepare& prepare, std::uint32_t end_ms, const std::vector<double>& lefts_ms) {
    const Lines expected = run_application(prepare, end_ms);
    for (const double left_ms : lefts_ms) {
        CAPTURE(left_ms);
        CHECK(first_difference(expected, run_application(started_before_the_wrap(prepare, left_ms), end_ms)) == "");
    }
    return expected;
}

/// The values of this field in the notes, in their order; "-" where it is missing.
inline std::vector<std::string> all_of(const Lines& trace, const std::string& key) {
    std::vector<std::string> values;
    for (const std::string& line : trace) {
        if (line.find("\"call\": \"values\"") == std::string::npos) {
            continue;
        }
        const std::string name = '"' + key + "\":";
        const std::size_t found = line.find(name);
        const std::size_t start = found + name.size();
        values.push_back(found == std::string::npos ? "-"
                                                    : line.substr(start, line.find_first_of(",}", start) - start));
    }
    return values;
}

/// The same as whole seconds, for a comparison with a tolerance.
inline std::vector<long> seconds_of(const Lines& trace, const std::string& key) {
    std::vector<long> values;
    for (const std::string& text : all_of(trace, key)) {
        values.push_back(text == "-" ? -1 : std::stol(text));
    }
    return values;
}

/// What the words with the status of the thermostat asked for in this time: "heat", "no heat", "both" or "nothing".
inline std::string asked_for(const Lines& trace, double from_ms, double to_ms) {
    constexpr std::uint32_t kHeating = 0x0100;
    bool heat = false;
    bool no_heat = false;
    for (const SentWord& sent : words_to_boiler(trace)) {
        const bool is_status = ((sent.word >> 16U) & 0xFFU) == kStatus;
        if (is_status && sent.time_ms >= from_ms && sent.time_ms < to_ms) {
            ((sent.word & kHeating) != 0 ? heat : no_heat) = true;
        }
    }
    if (heat && no_heat) {
        return "both";
    }
    if (!heat && !no_heat) {
        return "nothing";
    }
    return heat ? "heat" : "no heat";
}

/// When the main loop took the first answer after this time.
inline double time_of_answer(const Lines& trace, double after_ms) {
    for (const std::string& line : trace) {
        if (line.find(R"("call": "uart_read_bytes", "uart": 1, "data": "a00005)") != std::string::npos &&
            time_of(line) > after_ms) {
            return time_of(line);
        }
    }
    FAIL("no answer after " << after_ms);
    return 0;
}

/// The longest time without a word to the boiler.
inline double longest_silence_ms(const Lines& trace, double from_ms, double to_ms) {
    double last_ms = from_ms;
    double longest_ms = 0;
    for (const SentWord& sent : words_to_boiler(trace)) {
        if (sent.time_ms >= from_ms && sent.time_ms < to_ms) {
            longest_ms = std::max(longest_ms, sent.time_ms - last_ms);
            last_ms = sent.time_ms;
        }
    }
    return std::max(longest_ms, to_ms - last_ms);
}

}  // namespace ot3::device_test
