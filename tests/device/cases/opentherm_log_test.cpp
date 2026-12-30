// The OpenTherm log for the broker, the whole way: stored setting, main loop, OpenTherm task, MQTT client, message on
// `~/otlog` (spec 03d, 4.5).
#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

#include "cases/broker_rig.h"

namespace {

using ot3::device_test::BrokerRig;
using ot3::settings::Id;

/// What waits for the next state message, for 5 s and one pass of the client: 4 questions and 4 answers per second.
constexpr std::size_t kMostUnsent = 42;
constexpr std::uint32_t kLongestMs = 120'000;

std::vector<std::string> logs_of(const BrokerRig& rig) {
    std::vector<std::string> logs;
    for (const auto& message : rig.broker.taken) {
        if (message.topic.ends_with("otlog")) {
            CHECK(message.topic == "diyless_thermostat_010203040506/otlog");
            CHECK_FALSE(message.retained);
            logs.push_back(message.payload);
        }
    }
    return logs;
}

/// The message as the table in the spec wants it, for these words.
std::string expected(int format, const BrokerRig& rig, std::size_t from, std::size_t count) {
    std::string text;
    for (std::size_t i = from; i < from + count; ++i) {
        const std::string& word = rig.words.at(i);
        const std::string time = std::to_string(rig.times_ms.at(i));
        const bool is_last = i + 1 == from + count;
        switch (format) {
            case 1:
                text += word + (is_last ? "" : "\n");
                break;
            case 2:
                text += "\"" + word + (is_last ? "\"" : "\",");
                break;
            case 3:
                text += time + " " + word + (is_last ? "" : "\n");
                break;
            default:
                text += R"({"timestamp":)" + time + R"(,"command":")" + word + (is_last ? "\"}" : "\"},");
        }
    }
    return format == 1 || format == 3 ? text : "[" + text + "]";
}

/// All messages together have to hold every word once, in the right order.
void check_messages(int format, const BrokerRig& rig) {
    std::size_t next = 0;
    for (const std::string& message : logs_of(rig)) {
        const auto count = static_cast<std::size_t>(
            std::ranges::count_if(message, [](char character) { return character == 'T' || character == 'B'; }));
        REQUIRE(next + count <= rig.words.size());
        CHECK(message == expected(format, rig, next, count));
        next += count;
    }
    CHECK(next + kMostUnsent >= rig.words.size());
}

/// The words of all messages in form 1.
std::vector<std::string> lines_of(const std::vector<std::string>& messages) {
    std::vector<std::string> lines;
    for (const std::string& message : messages) {
        std::istringstream text(message);
        for (std::string line; std::getline(text, line);) {
            lines.push_back(line);
        }
    }
    return lines;
}

}  // namespace

TEST_CASE("with the stored setting 1 to 4 every word on the line reaches the broker, in the form of the setting") {
    for (const int format : {1, 2, 3, 4}) {
        CAPTURE(format);
        BrokerRig::run({{"OtMqttOut", static_cast<std::uint8_t>(format)}}, kLongestMs, [&](BrokerRig& rig) {
            rig.work_for(20'000);
            CHECK(logs_of(rig).size() >= 2);
            check_messages(format, rig);
        });
    }
}

TEST_CASE("with 0 no word is collected; the setting counts at once when it changes while the unit runs") {
    BrokerRig::run({{"OtMqttOut", std::uint8_t{0}}}, kLongestMs, [](BrokerRig& rig) {
        rig.work_for(20'000);
        CHECK(rig.words.size() > 2 * kMostUnsent);
        CHECK(logs_of(rig).empty());

        // On: only what comes from now on.
        const auto on = static_cast<std::ptrdiff_t>(rig.words.size());
        rig.unit.values.set<Id::OtMqttOut>(std::uint8_t{1});
        rig.work_for(12'000);
        const auto off = static_cast<std::ptrdiff_t>(rig.words.size());

        // Off: nothing goes out, nothing is collected.
        rig.unit.values.set<Id::OtMqttOut>(std::uint8_t{0});
        const std::size_t messages = logs_of(rig).size();
        CHECK(messages > 0);
        rig.work_for(12'000);
        CHECK(logs_of(rig).size() == messages);
        const auto on_again = static_cast<std::ptrdiff_t>(rig.words.size());

        // On again: first what had waited since then.
        rig.unit.values.set<Id::OtMqttOut>(std::uint8_t{1});
        rig.work_for(12'000);
        std::vector<std::string> wanted(rig.words.begin() + on, rig.words.begin() + off);
        wanted.insert(wanted.end(), rig.words.begin() + on_again, rig.words.end());
        const std::vector<std::string> lines = lines_of(logs_of(rig));
        REQUIRE(lines.size() + kMostUnsent >= wanted.size());
        REQUIRE(lines.size() <= wanted.size());
        wanted.resize(lines.size());
        CHECK(lines == wanted);
    });
}
