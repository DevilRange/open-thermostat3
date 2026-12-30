// F12 through the Bluetooth part of the device program: a thermometer that repeats itself (B161), one whose sensor chip
// does not answer (B162), and one that sends BTHome v2 (B163). And one with impossible values.
#include <doctest/doctest.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

#include "bluetooth_bench.h"
#include "ot3/mqtt_live.h"
#include "ot3/sensors_ble_packet.h"
#include "unit_bench.h"

namespace {

using ot3::device_test::Bench;
using ot3::device_test::kAddress;
using ot3::device_test::packet_with;
using ot3::device_test::run_bench;
using ot3::sim::Broadcast;

constexpr std::uint32_t kPacketEveryMs = 10'000;
constexpr std::uint32_t kMinuteMs = 60'000;

/// This packet again and again for so long.
void repeat(Bench& bench, const Broadcast& packet, std::uint32_t duration_ms) {
    const std::uint32_t start_ms = ot3::board::now_ms();
    while (ot3::board::now_ms() - start_ms < duration_ms) {
        bench.hear(packet);
        bench.run_for(kPacketEveryMs);
    }
}

/// 0.00 degrees and 0 %.
Broadcast empty_packet(std::uint8_t counter) {
    Broadcast packet = packet_with(0, counter);
    std::fill_n(packet.data.begin() + 10, 4, std::uint8_t{0});
    return packet;
}

/// 19.00 degrees and 40 %, as the firmware pvvx sends it from version 4.7 on.
Broadcast bthome_packet(std::uint8_t counter, std::uint8_t last = 0x56) {
    Broadcast packet = packet_with(0, 0, last);
    packet.data = {0x0E, 0x16, 0xD2, 0xFC, 0x40, 0x00, counter, 0x01, 0x5A, 0x02, 0x6C, 0x07, 0x03, 0xA0, 0x0F};
    return packet;
}

/// Catches what the log writes while it lives. Failures that the tests report meanwhile are in it too, so it shows the
/// text at its end.
class LogCatcher {
public:
    LogCatcher() : file_(std::tmpfile()), stdout_(dup(STDOUT_FILENO)) {
        REQUIRE(file_ != nullptr);
        REQUIRE(std::fflush(stdout) == 0);
        REQUIRE(dup2(fileno(file_), STDOUT_FILENO) >= 0);
    }
    LogCatcher(const LogCatcher&) = delete;
    LogCatcher& operator=(const LogCatcher&) = delete;
    LogCatcher(LogCatcher&&) = delete;
    LogCatcher& operator=(LogCatcher&&) = delete;
    ~LogCatcher() {
        const std::string all = text();
        dup2(stdout_, STDOUT_FILENO);
        close(stdout_);
        (void)std::fclose(file_);
        (void)std::fwrite(all.data(), 1, all.size(), stdout);
    }

    [[nodiscard]] std::string text() const {
        (void)std::fflush(stdout);
        std::string all;
        std::array<char, 512> part{};
        off_t place = 0;
        for (ssize_t size = 0; (size = pread(fileno(file_), part.data(), part.size(), place)) > 0; place += size) {
            all.append(part.data(), static_cast<std::size_t>(size));
        }
        return all;
    }
    [[nodiscard]] int count(std::string_view wanted) const {
        const std::string all = text();
        int found = 0;
        for (std::size_t at = all.find(wanted); at != std::string::npos; at = all.find(wanted, at + 1)) {
            ++found;
        }
        return found;
    }

private:
    std::FILE* file_;
    int stdout_;
};

/// What the broker is told of the thermometer after this packet.
ot3::mqtt::BluetoothReport told_after(const Broadcast& packet) {
    constexpr std::uint32_t kEndMs = 60'000;
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    ot3::sim::Board board(kernel);
    ot3::mqtt::LiveValues live;
    kernel.start_main([&] {
        const auto unit = std::make_unique<ot3::device_test::UnitBench>();
        unit->bluetooth.set_up();
        unit->bluetooth.start_radio();
        unit->start();
        unit->bluetooth.pass(ot3::board::now_ms(), ot3::control::RoomSource::Ble, kAddress);
        unit->values.set<ot3::settings::Id::TempSource>(2);
        board.radio().send(packet);
        ot3::board::wait_ms(100);
        unit->bluetooth.pass(ot3::board::now_ms(), ot3::control::RoomSource::Ble, kAddress);
        CHECK(unit->unit().in_main_loop([&live](ot3::network::MainLoop& main) { main.read(live); }));
        ot3::board::wait_ms(kEndMs);  // the host still has packets for the unit
    });
    kernel.run_until(kEndMs);
    REQUIRE(live.bluetooth.has_value());
    return *live.bluetooth;
}

}  // namespace

TEST_CASE("the same packet for 30 minutes: the thermometer has failed, until it sends another one (B161)") {
    run_bench([](Bench& bench) {
        bench.pass();
        bench.hear(packet_with(1'900, 1));
        bench.run_for(kPacketEveryMs);
        repeat(bench, packet_with(1'900, 2), 29 * kMinuteMs);
        CHECK(bench.reading().good);
        repeat(bench, packet_with(1'900, 2), 2 * kMinuteMs);
        CHECK(bench.has_failed());
        CHECK(bench.part.thermometer().repeats_itself());
        bench.hear(packet_with(1'900, 3));
        CHECK(bench.reading().good);
        CHECK(bench.reading().value_c == 19.0F);
    });
}

TEST_CASE("a transmitter that always sends the same packet stays good (B161)") {
    run_bench([](Bench& bench) {
        bench.pass();
        repeat(bench, packet_with(1'900, 7), 40 * kMinuteMs);
        CHECK(bench.reading().good);
    });
}

TEST_CASE("0.00 degrees with 0 % is no value: the source fails after 180 s, and a real value ends it (B162)") {
    run_bench([](Bench& bench) {
        bench.pass();
        for (std::uint8_t counter = 0; ot3::board::now_ms() < 177'000; ++counter) {
            bench.hear(empty_packet(counter));
            bench.run_for(2'000);
            CHECK_FALSE(bench.reading().ready);
        }
        bench.run_for(6'000);
        CHECK(bench.has_failed());
        bench.hear(packet_with(0, 90));  // the same temperature, but with a humidity
        CHECK(bench.reading().good);
        CHECK(bench.reading().value_c == 0.0F);
    });
}

TEST_CASE("an impossible temperature in a packet is no value, and the log names the first one in a row") {
    const LogCatcher log;
    run_bench([&log](Bench& bench) {
        bench.pass();
        bench.hear(packet_with(1'900, 1));
        bench.run_for(kPacketEveryMs);
        for (std::uint8_t counter = 2; counter < 6; ++counter) {
            bench.hear(packet_with(-30'000, counter));
            bench.run_for(kPacketEveryMs);
        }
        CHECK(bench.reading().good);
        CHECK(bench.reading().value_c == 19.0F);
        CHECK(bench.part.age_ms(ot3::board::now_ms()) > 4 * kPacketEveryMs);  // the age shown is that of the good one
        CHECK(log.count("no value") == 1);
        CHECK(log.count("W bluetooth: the thermometer reports -300.00 degrees, which is no value") == 1);
        bench.hear(packet_with(1'910, 6));
        CHECK(bench.reading().value_c == doctest::Approx(19.1));
        CHECK(bench.part.thermometer().statistics().lost() == 4);
        repeat(bench, packet_with(13'000, 7), 5 * kMinuteMs);
        CHECK(bench.has_failed());
        CHECK(log.count("no value") == 2);
        CHECK(log.count("reports 130.00 degrees") == 1);
        bench.hear(packet_with(1'920, 8));
        CHECK(bench.reading().good);
    });
}

TEST_CASE("three packets in one pass: each impossible one after a good one is in the log") {
    const LogCatcher log;
    run_bench([&log](Bench& bench) {
        bench.pass();
        bench.board.radio().send(packet_with(-4'500, 1));
        bench.board.radio().send(packet_with(1'900, 2));
        bench.hear(packet_with(8'501, 3));
        CHECK(bench.reading().value_c == 19.0F);
        CHECK(log.count("reports -45.00 degrees") == 1);
        CHECK(log.count("reports 85.01 degrees") == 1);
    });
}

TEST_CASE("an impossible temperature over a connection is a failed read, which is repeated soon") {
    const LogCatcher log;
    run_bench([&log](Bench& bench) {
        const Broadcast stock{
            .address = packet_with(0, 0).address,
            .rssi_dbm = -60,
            .data = {0x02, 0x01, 0x06, 0x11, 0x16, 0x95, 0xFE, 0x50, 0x51, 0x52, 0x53,
                     0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5A, 0x5B, 0x5C, 0x5D},
        };
        ot3::sim::StockThermometer& thermometer = bench.board.radio().link().thermometer();
        thermometer = {.address = stock.address, .value = {0xFF, 0x7F, 0x2D, 0xAB, 0x0B}};  // 327.67 degrees
        bench.pass();
        bench.hear(stock);
        bench.run_for(10'000);
        CHECK_FALSE(bench.reading().ready);
        CHECK(bench.part.thermometer().statistics().lost() > 1);
        CHECK(log.count("no value") == 1);
        CHECK(log.count("reports 327.67 degrees") == 1);
        thermometer.value = {0x59, 0x08, 0x2D, 0xAB, 0x0B};
        bench.run_for(5'000);
        CHECK(bench.reading().good);
        CHECK(bench.reading().value_c == doctest::Approx(21.37));
        CHECK_FALSE(bench.board.radio().link().is_open());
    });
}

TEST_CASE("the broker gets no battery value that a thermometer with BTHome does not tell (B163)") {
    const ot3::mqtt::BluetoothReport bthome = told_after(bthome_packet(1));
    CHECK(bthome.connected);
    CHECK(bthome.battery_percent == 90);
    CHECK_FALSE(bthome.battery_mv.has_value());
    Broadcast only_voltage = bthome_packet(1);
    only_voltage.data = {0x0A, 0x16, 0xD2, 0xFC, 0x40, 0x02, 0x6C, 0x07, 0x0C, 0x04, 0x0B};
    const ot3::mqtt::BluetoothReport voltage = told_after(only_voltage);
    CHECK(voltage.connected);
    CHECK(voltage.battery_mv == 2820);
    CHECK_FALSE(voltage.battery_percent.has_value());
    Broadcast empty_battery = packet_with(1'900, 1);
    std::fill_n(empty_battery.data.begin() + 14, 3, std::uint8_t{0});
    const ot3::mqtt::BluetoothReport custom = told_after(empty_battery);
    CHECK(custom.connected);
    CHECK(custom.battery_mv == 0);  // the custom format always tells it, also a 0
    CHECK(custom.battery_percent == 0);
}

TEST_CASE("a thermometer with BTHome is the room sensor, and keeps its place in a full list (B163)") {
    run_bench([](Bench& bench) {
        bench.pass();
        bench.hear(bthome_packet(1));
        CHECK(bench.reading().good);
        CHECK(bench.reading().value_c == 19.0F);
        REQUIRE(bench.part.start_search(ot3::board::now_ms()));
        for (std::uint8_t last = 1; last <= 11; ++last) {
            bench.hear(bthome_packet(1, last));
        }
        bench.hear(bthome_packet(2));
        const auto found = bench.part.found();
        CHECK(found.size() == ot3::sensors::ScanList::kMost);
        CHECK(std::ranges::any_of(found, [](const ot3::sensors::FoundThermometer& device) {
            return ot3::sensors::is_configured(device.address, kAddress);
        }));
    });
}
