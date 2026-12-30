// Plays back what real thermometers send (tests/data/ble/thermometers.json) and compares with what the original holds
// then, which stands in the same file.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

#include "bluetooth_bench.h"
#include "json.h"

namespace {

using ot3::device_test::Bench;
using ot3::device_test::run_bench;
using ot3::json::Value;
using Fault = ot3::sim::StockThermometer::Fault;

constexpr std::uint32_t kStartMs = 1'000;   // the radio listens by then
constexpr std::uint32_t kReadMs = 125'000;  // from one read to the next one

const Value& file() {
    static const Value content = ot3::json::load(OT3_THERMOMETERS);
    return content;
}

std::vector<std::uint8_t> bytes_of(const std::string& hex) {
    constexpr int kHex = 16;
    std::vector<std::uint8_t> bytes;
    for (std::size_t at = 0; at + 1 < hex.size(); at += 2) {
        bytes.push_back(static_cast<std::uint8_t>(std::strtoul(hex.substr(at, 2).c_str(), nullptr, kHex)));
    }
    return bytes;
}

std::array<std::uint8_t, 6> address_of(std::string text) {
    std::erase(text, ':');
    std::array<std::uint8_t, 6> address{};
    std::ranges::copy(bytes_of(text), address.begin());
    return address;
}

/// An ordinary radio hears only the first kind of packets.
bool can_be_heard(const Value& thermometer) {
    return thermometer["phy"].text() == "1M";
}

void send_all(Bench& bench, const Value& thermometer) {
    for (const Value& packet : thermometer["advertising"].items()) {
        const auto count = packet.has("count") ? packet["count"].integer<std::uint32_t>() : 1U;
        const auto every_ms = packet.has("every_ms") ? packet["every_ms"].integer<std::uint32_t>() : 0U;
        const ot3::sim::Broadcast broadcast{
            .address = address_of(thermometer["address"].text()),
            .rssi_dbm = thermometer["rssi"].integer<std::int8_t>(),
            .data = bytes_of(packet["data"].text()),
        };
        for (std::uint32_t number = 0; number < count; ++number) {
            const std::uint32_t at_ms = kStartMs + packet["from_ms"].integer<std::uint32_t>() + (number * every_ms);
            bench.board.kernel().at(at_ms, [&radio = bench.board.radio(), broadcast] { radio.send(broadcast); });
        }
    }
}

void check_values(const Bench& bench, const Value& expected) {
    const ot3::sensors::ThermometerValues& values = bench.part.thermometer().values();
    CHECK(values.temperature_c == doctest::Approx(expected["temperature"].number()));
    CHECK(values.humidity_percent == expected["humidity"].integer<int>());
    CHECK(values.battery_mv == expected["battery_mv"].integer<int>());
    CHECK(values.battery_percent == expected["battery_level"].integer<int>());
}

void check_state(const Bench& bench, const Value& expected) {
    const std::string& state = expected["state"].text();
    const auto at_ms = expected["at_ms"].integer<std::uint32_t>();
    CAPTURE(at_ms);
    CHECK(bench.reading().ready == (state != "not ready"));
    CHECK(bench.reading().good == (state == "good"));
    CHECK(bench.part.thermometer().schedule().is_on() == expected.has("connected_mode"));
    if (state != "not ready") {
        check_values(bench, expected);
        CHECK(bench.part.thermometer().statistics().received() == expected["received"].integer<std::uint32_t>());
        CHECK(bench.part.thermometer().statistics().lost() == expected["lost"].integer<std::uint32_t>());
    }
}

/// Until the next read has ended.
void wait_for_read(Bench& bench) {
    using ot3::sensors::ReadStep;
    const ot3::sensors::ReadSchedule& schedule = bench.part.thermometer().schedule();
    const std::uint8_t number = schedule.number();
    const std::uint32_t start_ms = ot3::board::now_ms();
    while ((schedule.number() == number || schedule.step() != ReadStep::None) &&
           ot3::board::now_ms() - start_ms < kReadMs) {
        bench.pass();
    }
}

void check_reads(Bench& bench, const Value& reads) {
    for (const Value& read : reads.items()) {
        const Value& expected = read["expected_original"];
        const std::uint32_t received = bench.part.thermometer().statistics().received();
        const std::uint32_t lost = bench.part.thermometer().statistics().lost();
        bench.board.radio().link().thermometer().value = bytes_of(read["value"].text());
        wait_for_read(bench);
        // B162 is on: 0.00 degrees with 0 % is no value, which the original accepts.
        const bool accepted = expected["accepted"].number() != 0.0 && read["value"].text() != "0000000000";
        CHECK(bench.part.thermometer().statistics().received() == received + (accepted ? 1 : 0));
        CHECK(bench.part.thermometer().statistics().lost() == lost + (accepted ? 0 : 1));
        if (accepted) {
            CHECK(bench.reading().good);
            check_values(bench, expected);
        }
    }
}

void check_attempts(Bench& bench, const Value& attempts) {
    const std::map<std::string, Fault> faults{
        {"no answer to the connection request", Fault::OutOfReach},
        {"connection lost before the service is found", Fault::LostBeforeService},
        {"service missing", Fault::NoService},
        {"characteristic missing", Fault::NoCharacteristic},
        {"no answer to the read", Fault::SilentToRead},
        {"connection lost during the read", Fault::LostDuringRead},
    };
    std::uint32_t failures = 0;
    for (const Value& attempt : attempts.items()) {
        const std::string& what = attempt.text();
        CAPTURE(what);
        const bool works = what.starts_with("value ");
        bench.board.radio().link().thermometer().fault = works ? Fault::None : faults.at(what);
        if (works) {
            bench.board.radio().link().thermometer().value = bytes_of(what.substr(what.find(' ') + 1));
        }
        wait_for_read(bench);
        failures += works ? 0 : 1;
        CHECK(bench.part.thermometer().statistics().lost() == failures);
        CHECK(bench.reading().good == works);
    }
}

/// Where the fixes give something else: BTHome is read (F12), 0.00 degrees with 0 % is no value, nor is -45.
bool check_fixed(const std::string& name, const Value& expected, const Bench& bench) {
    if (name == "bthome-new") {
        const bool is_first = expected["at_ms"].integer<std::uint32_t>() == 0;
        CHECK(bench.reading().good);
        CHECK(bench.reading().value_c == doctest::Approx(is_first ? 20.79 : 20.85));
        return true;
    }
    if (name == "zero-from-the-start") {
        CHECK_FALSE(bench.reading().ready);
        return true;
    }
    constexpr std::uint32_t kImpossibleAtMs = 20'000;
    if (name == "damaged" && expected["at_ms"].integer<std::uint32_t>() >= kImpossibleAtMs) {
        const bool is_impossible = expected["at_ms"].integer<std::uint32_t>() == kImpossibleAtMs;
        CHECK(bench.reading().good);
        CHECK(bench.reading().value_c == doctest::Approx(is_impossible ? 21.5 : 21.51));
        CHECK(bench.part.thermometer().statistics().received() == (is_impossible ? 2 : 3));
        CHECK(bench.part.thermometer().statistics().lost() == (is_impossible ? 0 : 1));
        return true;
    }
    return false;
}

/// The last pass is right after this time, so that it takes what is sent at it.
void run_until(Bench& bench, std::uint32_t time_ms) {
    while (ot3::board::now_ms() + ot3::device_test::kPassMs <= time_ms) {
        bench.pass();
    }
    ot3::board::wait_ms(time_ms + 1 - ot3::board::now_ms());
    bench.part.pass(ot3::board::now_ms(), bench.source, bench.address);
}

void play(Bench& bench, const Value& example) {
    bench.address = example["configured_address"].text();
    bench.board.radio().lose_no_packets();  // the list has only those that arrive
    for (const Value& thermometer : example["thermometers"].items()) {
        if (can_be_heard(thermometer)) {
            send_all(bench, thermometer);
        }
    }
    if (const Value* connection = example["thermometers"][0].find("connection")) {
        bench.board.radio().link().thermometer().address = address_of(example["configured_address"].text());
        if (const Value* reads = connection->find("reads")) {
            check_reads(bench, *reads);
        } else {
            check_attempts(bench, (*connection)["attempts"]);
        }
        return;
    }
    for (const Value& expected : example["expected_original"].items()) {
        run_until(bench, kStartMs + expected["at_ms"].integer<std::uint32_t>());
        if (!check_fixed(example["id"].text(), expected, bench)) {
            check_state(bench, expected);
        }
    }
}

}  // namespace

TEST_CASE("what real thermometers send gives what the original makes of it") {
    CHECK(file()["cases"].size() == 24);
    for (const Value& example : file()["cases"].items()) {
        const std::string& name = example["id"].text();
        CAPTURE(name);
        run_bench([&example](Bench& bench) { play(bench, example); });
    }
}
