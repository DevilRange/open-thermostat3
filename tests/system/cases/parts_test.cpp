// The building blocks of the simulation: chance, calendar, words, frames, the text form of scenarios.
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "calendar.h"
#include "noise.h"
#include "ot_word.h"
#include "random_scenario.h"
#include "scenario.h"
#include "uart_frame.h"

namespace ot3::sim {
namespace {

TEST_CASE("chance depends only on seed, stream and index") {
    CHECK(random_bits(7, Stream::Weather, 1000) == random_bits(7, Stream::Weather, 1000));
    CHECK(random_bits(7, Stream::Weather, 1000) != random_bits(8, Stream::Weather, 1000));
    CHECK(random_bits(7, Stream::Weather, 1000) != random_bits(7, Stream::Clouds, 1000));
    CHECK(random_bits(7, Stream::Weather, 1000) != random_bits(7, Stream::Weather, 1001));
}

TEST_CASE("random numbers fill their range evenly") {
    constexpr int kThrows = 10000;
    double sum = 0.0;
    double lowest = 1.0;
    double highest = 0.0;
    for (int i = 0; i < kThrows; ++i) {
        const double value = random_unit(3, Stream::Generator, i);
        sum += value;
        lowest = std::min(lowest, value);
        highest = std::max(highest, value);
    }
    CHECK(sum / kThrows == doctest::Approx(0.5).epsilon(0.02));
    CHECK(lowest >= 0.0);
    CHECK(lowest < 0.01);
    CHECK(highest < 1.0);
    CHECK(highest > 0.99);
}

TEST_CASE("the drift has no jumps") {
    double before = random_drift(5, Stream::Weather, 0, kHourMs);
    for (std::int64_t t = kMinuteMs; t < kDayMs; t += kMinuteMs) {
        const double now = random_drift(5, Stream::Weather, t, kHourMs);
        CHECK(std::abs(now - before) < 0.06);
        before = now;
    }
}

TEST_CASE("local time follows summer time") {
    const std::int64_t spring = utc_midnight(2027, 3, 28);  // the last Sunday in March
    CHECK(central_european_time(spring + 3599).hour == 1);
    CHECK(central_european_time(spring + 3600).hour == 3);
    const std::int64_t autumn = utc_midnight(2027, 10, 31);
    CHECK(central_european_time(autumn + 3599).hour == 2);
    CHECK(central_european_time(autumn + 3600).hour == 2);
    CHECK(central_european_time(autumn + 7200).hour == 3);
    const WallClock clock = central_european_time(spring);
    CHECK(clock.weekday == 0);
    CHECK(clock.day_of_year == 86);
    CHECK(clock.valid);
}

TEST_CASE("words are packed as OpenTherm wants them") {
    // Calculated by hand from docs/research/opentherm.md: type in bits 28 to 30, even number of ones.
    CHECK(pack({.type = WordType::WriteData, .id = 1, .data = f88(40.0)}) == 0x10012800U);
    CHECK(pack({.type = WordType::ReadData, .id = 0, .data = 0x0300}) == 0x00000300U);
    CHECK(pack({.type = WordType::ReadData, .id = 25, .data = 0}) == 0x80190000U);
    const Word word = unpack(0xC0193C80U);
    CHECK(word.type == WordType::ReadAck);
    CHECK(word.id == 25);
    CHECK(from_f88(word.data) == doctest::Approx(60.5));
    CHECK(from_f88(f88(-5.25)) == doctest::Approx(-5.25));
    CHECK_FALSE(parity_is_even(0x00000001U));
}

TEST_CASE("frames survive the way through the reader, damaged ones do not") {
    const std::vector<std::uint8_t> payload{0x12, 0xA0, 0x60, 0xFF};
    std::vector<std::uint8_t> stream{0x33};  // noise before the frame
    append_frame(stream, frame_id::kOpenThermRequest, payload);
    const std::vector<std::uint8_t> request{0x33, 0xA0, 0, 4, 1, 2, 0xA, 0, 6, 0, 0xF, 0xF, 0, 0, 0, 0, 0x60};
    CHECK(stream == request);

    const auto frames_in = [](const std::vector<std::uint8_t>& bytes) {
        FrameReader reader;
        std::vector<UartFrame> frames;
        for (const std::uint8_t byte : bytes) {
            if (const auto frame = reader.push(byte)) {
                frames.push_back(*frame);
            }
        }
        return frames;
    };
    const std::vector<UartFrame> frames = frames_in(stream);
    REQUIRE(frames.size() == 1);
    CHECK(frames[0].id == frame_id::kOpenThermRequest);
    CHECK(frames[0].payload == payload);

    stream.erase(stream.begin() + 4);
    CHECK(frames_in(stream).empty());
    CHECK(from_little_endian(little_endian(0x12345678U)) == 0x12345678U);
}

TEST_CASE("a scenario and its text are the same thing") {
    const Scenario scenario = random_scenario(11, {});
    const ScenarioOrError copy = scenario_from_text(to_text(scenario));
    REQUIRE(copy.scenario);
    CHECK(*copy.scenario == scenario);
}

TEST_CASE("a seed gives the same scenario with every compiler") {
    // FNV-1a over the text. After a wanted change of the generator, copy the new numbers from the failure.
    const auto hash = [](std::uint64_t seed) {
        std::uint64_t value = 0xCBF29CE484222325U;
        for (const char letter : to_text(random_scenario(seed, {}))) {
            value = (value ^ static_cast<std::uint8_t>(letter)) * 0x100000001B3U;
        }
        return value;
    };
    CHECK(hash(1) == 566192637341537120U);
    CHECK(hash(2) == 6623529733628056836U);
    CHECK(hash(77) == 9596600718847433973U);
}

TEST_CASE("mistakes in a scenario text are named with their line") {
    CHECK(scenario_from_text("seed 1\nduration 60\n\n# all of it\nat 0 mode 0 # off\n").scenario.has_value());
    CHECK(scenario_from_text("seed 1\nat 0 mood 1\n").error == "line 2: at 0 mood 1");
    CHECK_FALSE(scenario_from_text("at 0 mode 4").scenario);  // out of range
    CHECK_FALSE(scenario_from_text("at 0 mode nan").scenario);
    CHECK_FALSE(scenario_from_text("at -1 mode 1").scenario);
    CHECK_FALSE(scenario_from_text("at 0 mode").scenario);
    CHECK_FALSE(scenario_from_text("seed").scenario);
    CHECK_FALSE(scenario_from_text("seed x").scenario);
    CHECK_FALSE(scenario_from_text("speed 1").scenario);
}

TEST_CASE("events are kept in the order of time") {
    Scenario scenario;
    scenario.at(500, Knob::Mode, 1).at(0, Knob::Mode, 0).at(500, Knob::Kp, 10);
    REQUIRE(scenario.events.size() == 3);
    CHECK(scenario.events[0].value == 0.0);
    CHECK(scenario.events[1].knob == Knob::Mode);
    CHECK(scenario.events[2].knob == Knob::Kp);
}

}  // namespace
}  // namespace ot3::sim
