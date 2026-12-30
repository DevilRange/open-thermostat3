#include "ot3/mqtt_log.h"

#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "json.h"
#include "ot3/mqtt_broker.h"

namespace {

using namespace ot3::mqtt;
using ot3::link::TrafficEntry;

const std::vector<TrafficEntry> kEntries = {{.time_ms = 4'294'967'295U, .word = 0x80190000, .from_boiler = true},
                                            {.time_ms = 7, .word = 0x300, .from_boiler = false}};

std::string log_of(LogFormat format, bool all_digits = false) {
    std::array<char, 256> buffer{};
    return std::string(write_log(format, kEntries, all_digits, buffer).value_or("too long"));
}

TEST_CASE("the four formats of the log") {
    CHECK(log_of(LogFormat::Lines) == "B80190000\nT0300");
    CHECK(log_of(LogFormat::List) == R"(["B80190000","T0300"])");
    CHECK(log_of(LogFormat::LinesWithTime) == "4294967295 B80190000\n7 T0300");
    CHECK(log_of(LogFormat::ListWithTime) ==
          R"([{"timestamp":4294967295,"command":"B80190000"},{"timestamp":7,"command":"T0300"}])");
}

TEST_CASE("there is nothing to send without a format or without entries") {
    CHECK(log_of(LogFormat::None).empty());
    std::array<char, 1> buffer{};
    for (const LogFormat format : {LogFormat::Lines, LogFormat::List, LogFormat::ListWithTime}) {
        const auto text = write_log(format, {}, false, buffer);
        REQUIRE(text.has_value());
        CHECK(text->empty());
    }
}

TEST_CASE("a setting above 4 means no log") {
    CHECK(log_format(0) == LogFormat::None);
    CHECK(log_format(1) == LogFormat::Lines);
    CHECK(log_format(4) == LogFormat::ListWithTime);
    CHECK(log_format(5) == LogFormat::None);
    CHECK(log_format(255) == LogFormat::None);
}

TEST_CASE("words are collected for every setting but 0") {
    CHECK_FALSE(ot3::mqtt::collects_log(0));
    CHECK(ot3::mqtt::collects_log(1));
    CHECK(ot3::mqtt::collects_log(5));
    static_assert(ot3::mqtt::log_size(ot3::mqtt::kMostLogEntries) <= ot3::mqtt::kMessageBuffer);
}

TEST_CASE("log_size is enough for the longest entries in every format, and too little is reported") {
    const std::vector<TrafficEntry> entries(50, kEntries[0]);
    std::vector<char> buffer(log_size(entries.size()));
    for (const LogFormat format :
         {LogFormat::Lines, LogFormat::List, LogFormat::LinesWithTime, LogFormat::ListWithTime}) {
        const auto text = write_log(format, entries, true, buffer);
        REQUIRE(text.has_value());
        CHECK_FALSE(write_log(format, entries, true, std::span(buffer).first(text->size() - 1)).has_value());
    }
}

}  // namespace
