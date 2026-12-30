// Which answers of the radio NimBLE gets to see, as a rule of its own without a radio. How the real NimBLE takes late
// and doubled ones is tried in the emulator (bluetooth_in_emulator.py, "radio-late" and "radio-twice").
#include "answer_gate.h"

#include <doctest/doctest.h>

#include <cstdint>
#include <vector>

namespace {

using ot3::bluetooth::AnswerGate;

constexpr std::uint16_t kReset = 0x0C03;
constexpr std::uint16_t kVersion = 0x1001;
constexpr std::uint16_t kConnect = 0x200D;
constexpr std::uint16_t kCompletedPackets = 0x0C35;

std::vector<std::uint8_t> complete(std::uint16_t command) {
    return {0x0E, 4, 1, static_cast<std::uint8_t>(command), static_cast<std::uint8_t>(command >> 8), 0};
}

std::vector<std::uint8_t> status(std::uint16_t command) {
    return {0x0F, 4, 0, 1, static_cast<std::uint8_t>(command), static_cast<std::uint8_t>(command >> 8)};
}

}  // namespace

TEST_CASE("One answer passes for each command, of either kind") {
    AnswerGate gate;
    CHECK_FALSE(gate.lets_through(complete(kReset), 0));  // nothing was sent
    gate.sent(kReset, 10);
    CHECK(gate.lets_through(complete(kReset), 11));
    CHECK_FALSE(gate.lets_through(complete(kReset), 11));
    gate.sent(kConnect, 20);
    CHECK(gate.lets_through(status(kConnect), 20));
    CHECK_FALSE(gate.lets_through(status(kConnect), 21));
}

TEST_CASE("An answer after the time limit is dropped, also over the wrap of the counter") {
    for (const std::uint32_t start_ms : {0U, 0xFFFFFF00U}) {
        AnswerGate gate;
        gate.sent(kReset, start_ms);
        CHECK_FALSE(gate.lets_through(complete(kReset), start_ms + AnswerGate::kLongestMs));
        CHECK(gate.lets_through(complete(kReset), start_ms + AnswerGate::kLongestMs - 1));
    }
}

TEST_CASE("Late answers to earlier commands do not reach a later one") {
    AnswerGate gate;
    gate.sent(kReset, 0);
    gate.sent(kVersion, 2'000);
    CHECK_FALSE(gate.lets_through(complete(kReset), 2'001));
    CHECK(gate.lets_through(complete(kVersion), 2'002));
}

TEST_CASE("Nothing is waited for after a command that was not sent, or that has no answer") {
    AnswerGate gate;
    gate.sent(kReset, 0);
    gate.not_sent();
    CHECK_FALSE(gate.lets_through(complete(kReset), 1));
    gate.sent(kCompletedPackets, 2);
    CHECK_FALSE(gate.lets_through(complete(kCompletedPackets), 3));
}

TEST_CASE("What is no answer to a command always passes") {
    AnswerGate gate;
    const std::vector<std::vector<std::uint8_t>> events{
        {0x3E, 3, 2, 1, 0},        // a packet that was heard
        {0x05, 4, 0, 0x40, 0, 8},  // the end of a connection
        {0x0E, 3, 1, 0, 0},        // how many commands the radio takes
        status(0),
        {0x0E, 2, 1, 3},  // too short: NimBLE refuses it
        {0x0F, 3, 0, 1, 3},
        {},
    };
    for (const std::vector<std::uint8_t>& event : events) {
        CHECK(gate.lets_through(event, 5));
    }
}
