// The Bluetooth thermometer: when the radio listens, what the control gets, and the search of the user. The packets
// are the first ones of specs/vectors/05-ble.json, with other values where a case needs them.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

#include "bluetooth_bench.h"

namespace {

using ot3::control::RoomSource;
using ot3::device_test::Bench;
using ot3::device_test::kAddress;
using ot3::device_test::kPassMs;
using ot3::device_test::packet_with;
using ot3::device_test::run_bench;
using ot3::sim::Broadcast;

}  // namespace

TEST_CASE("the radio is silent unless Bluetooth is the room source or the user searches") {
    const ot3::sim::Trace silent = run_bench([](Bench& bench) {
        bench.source = RoomSource::Builtin;
        bench.run_for(60'000);
    });
    CHECK(silent.count("nimble_port_run") == 1);  // started all the same, as the original does
    CHECK(silent.count("ble_gap_disc") == 0);
    const ot3::sim::Trace chosen = run_bench([](Bench& bench) {
        bench.run_for(60'000);
        CHECK(bench.board.radio().is_scanning());
        bench.source = RoomSource::Pushed;
        bench.pass();
        CHECK_FALSE(bench.board.radio().is_scanning());
        bench.run_for(60'000);
    });
    CHECK(chosen.count("ble_gap_disc") == 6);
}

TEST_CASE("the start of the radio does not write the address of the unit into the log") {
    const ot3::sim::Trace trace = run_bench([](Bench& bench) { bench.pass(); });
    const auto place_of = [&trace](std::string_view text) {
        return std::ranges::find_if(trace.lines(),
                                    [text](const std::string& line) { return line.find(text) != std::string::npos; });
    };
    // ESP-IDF 5.5.7 writes "Bluetooth MAC: ..." as information of BLE_INIT, while the controller starts.
    const auto quiet = place_of(R"("tag": "BLE_INIT", "level": 2)");
    REQUIRE(quiet != trace.lines().end());
    CHECK(quiet < place_of("nimble_port_init"));
}

TEST_CASE("a packet of the chosen thermometer is the room temperature, one of another is not") {
    run_bench([](Bench& bench) {
        bench.pass();
        CHECK_FALSE(bench.reading().ready);
        bench.hear(packet_with(2'345, 1, 0x57));
        CHECK_FALSE(bench.reading().ready);
        bench.hear(packet_with(2'150, 1));
        CHECK(bench.reading().ready);
        CHECK(bench.reading().good);
        CHECK(bench.reading().value_c == 21.5F);
        bench.hear(packet_with(-350, 2));
        CHECK(bench.reading().value_c == -3.5F);
    });
}

TEST_CASE("a value that comes in the millisecond 0 of the counter has an age like every other (O2)") {
    run_bench([](Bench& bench) {
        const auto pass_at = [&bench](std::uint32_t now_ms) {
            bench.part.pass(now_ms, bench.source, bench.address);
            ot3::board::wait_ms(kPassMs);
        };
        pass_at(0U - kPassMs);
        bench.board.radio().send(packet_with(2'150, 1));
        ot3::board::wait_ms(kPassMs);
        CHECK_FALSE(bench.part.age_ms(0U - 1).has_value());
        pass_at(0);
        pass_at(kPassMs);
        CHECK(bench.part.age_ms(kPassMs) == kPassMs);
        CHECK(bench.part.reading(kPassMs).good);
    });
}

TEST_CASE("a thermometer that falls silent has failed, and is good again with its next packet") {
    run_bench([](Bench& bench) {
        bench.pass();
        bench.hear(packet_with(2'150, 1));
        bench.run_for(179'000);
        CHECK(bench.reading().good);
        bench.run_for(2'000);
        CHECK(bench.has_failed());
        bench.run_for(600'000);
        CHECK(bench.has_failed());
        bench.hear(packet_with(2'000, 90));
        CHECK(bench.reading().good);
        CHECK(bench.reading().value_c == 20.0F);
    });
}

TEST_CASE("a radio that does not start or never answers: the source fails after 180 s, and nobody waits") {
    const std::function<void(ot3::sim::BluetoothRadio&)> faults[] = {
        [](ot3::sim::BluetoothRadio& radio) { radio.break_start(); },
        [](ot3::sim::BluetoothRadio& radio) { radio.set_answering(false); },
    };
    for (const auto& fault : faults) {
        const ot3::sim::Trace trace = run_bench(
            [](Bench& bench) {
                CHECK(ot3::board::now_ms() == 0);
                bench.run_for(179'000);
                CHECK_FALSE(bench.has_failed());
                CHECK_FALSE(bench.part.start_search(ot3::board::now_ms()));
                bench.run_for(2'000);
                CHECK(bench.has_failed());
            },
            fault);
        CHECK(trace.count("ble_gap_disc") == 0);
    }
}

TEST_CASE("a radio that stops answering is listened to again as soon as it answers") {
    run_bench([](Bench& bench) {
        bench.pass();
        bench.board.radio().set_answering(false);
        bench.run_for(5'000);
        CHECK_FALSE(bench.board.radio().is_scanning());
        bench.board.radio().set_answering(true);
        bench.pass();
        CHECK(bench.board.radio().is_scanning());
        bench.hear(packet_with(2'150, 1));
        CHECK(bench.reading().good);
    });
}

TEST_CASE("a scan that does not start is tried again once a second") {
    const ot3::sim::Trace trace = run_bench([](Bench& bench) {
        bench.board.radio().refuse_scans(3);
        bench.run_for(2'900);
        CHECK_FALSE(bench.board.radio().is_scanning());
        bench.run_for(500);
        CHECK(bench.board.radio().is_scanning());
    });
    CHECK(trace.count("ble_gap_disc") == 4);
}

TEST_CASE("a flood of packets, foreign ones and damaged ones, does not hide the thermometer") {
    run_bench([](Bench& bench) {
        constexpr int kSeconds = 60;
        constexpr int kForeign = 300;  // in a second
        bench.pass();
        for (int second = 0; second < kSeconds; ++second) {
            for (int number = 0; number < kForeign; ++number) {
                Broadcast foreign = packet_with(3'000, 1);
                foreign.address = {0x11, 0x22, 0x33, 0x44, 0x55, static_cast<std::uint8_t>(number)};
                bench.board.radio().send(foreign);
                Broadcast damaged = packet_with(3'000, 1);
                const auto kept = static_cast<std::ptrdiff_t>(static_cast<std::size_t>(number) % damaged.data.size());
                damaged.data.erase(damaged.data.begin() + kept, damaged.data.end());
                bench.board.radio().send(damaged);
            }
            bench.board.radio().send(packet_with(2'150, static_cast<std::uint8_t>(second)));
            bench.run_for(1'000);
            CHECK(bench.reading().good);
            CHECK(bench.reading().value_c == 21.5F);
        }
        CHECK(bench.part.thermometer().statistics().lost() == 0);
    });
}

TEST_CASE("the search: 30 s, what it finds, and the thermometer goes on meanwhile") {
    const ot3::sim::Trace trace = run_bench([](Bench& bench) {
        bench.run_for(1'000);
        REQUIRE(bench.part.start_search(ot3::board::now_ms()));
        CHECK_FALSE(bench.part.start_search(ot3::board::now_ms()));
        bench.hear(packet_with(2'150, 1));
        bench.hear(packet_with(1'900, 7, 0x57));
        bench.hear(packet_with(1'800, 8, 0x57));
        CHECK(bench.reading().value_c == 21.5F);
        ot3::screen::View view;
        bench.part.show(view);
        CHECK(view.bluetooth.is_scanning);
        REQUIRE(view.bluetooth.found.size() == 2);
        CHECK(view.bluetooth.found[0] == kAddress);
        CHECK(view.bluetooth.found[1] == "a4:c1:38:12:34:57");
        CHECK(view.system.bluetooth_sensor.signal_dbm == -60);
        bench.run_for(29'000);
        CHECK(bench.part.is_searching());
        bench.run_for(1'000);
        CHECK_FALSE(bench.part.is_searching());
        CHECK(bench.board.radio().is_scanning());  // for the room again
        bench.part.show(view);
        CHECK_FALSE(view.bluetooth.is_scanning);
        CHECK(view.bluetooth.found.size() == 2);
        REQUIRE(bench.part.start_search(ot3::board::now_ms()));
        CHECK(bench.part.found().empty());
    });
    CHECK(trace.count("ble_gap_disc_cancel") == 2);
}

TEST_CASE("a search whose end is never reported ends after 31 s, whatever the room source is") {
    for (const RoomSource source : {RoomSource::Ble, RoomSource::Builtin}) {
        run_bench([source](Bench& bench) {
            bench.source = source;
            bench.pass();
            bench.board.radio().lose_ends();
            REQUIRE(bench.part.start_search(ot3::board::now_ms()));
            bench.run_for(30'800);
            CHECK(bench.part.is_searching());
            bench.run_for(400);
            CHECK_FALSE(bench.part.is_searching());
            CHECK(bench.board.radio().is_scanning() == (source == RoomSource::Ble));
            CHECK(bench.part.start_search(ot3::board::now_ms()));
        });
    }
}

TEST_CASE("a search that the web page starts in the middle of a pass goes on after it") {
    run_bench([](Bench& bench) {
        bench.run_for(1'000);
        const std::uint32_t pass_ms = ot3::board::now_ms();
        ot3::board::wait_ms(5);
        REQUIRE(bench.part.start_search(ot3::board::now_ms()));
        bench.part.pass(pass_ms, bench.source, bench.address);
        CHECK(bench.part.is_searching());
        bench.hear(packet_with(2'345, 1, 0x57));
        CHECK(bench.part.found().size() == 1);
        bench.run_for(32'000);
        CHECK_FALSE(bench.part.is_searching());
    });
}

TEST_CASE("a search that cannot start leaves nothing behind") {
    run_bench([](Bench& bench) {
        bench.pass();
        bench.board.radio().refuse_scans(1);
        CHECK_FALSE(bench.part.start_search(ot3::board::now_ms()));
        CHECK_FALSE(bench.part.is_searching());
        bench.pass();
        CHECK(bench.board.radio().is_scanning());
    });
}

TEST_CASE("packets of another thermometer do not make the last value young again") {
    run_bench([](Bench& bench) {
        bench.pass();
        bench.hear(packet_with(2'150, 1));
        for (std::uint8_t counter = 1; counter <= 60; ++counter) {
            bench.run_for(1'000);
            bench.hear(packet_with(1'900, counter, 0x57));
        }
        CHECK(bench.reading().value_c == 21.5F);
        CHECK(bench.part.age_ms(ot3::board::now_ms()).value_or(0) >= 60'000);
    });
}

TEST_CASE("the age of the last value stops at 24 days and does not start again when the counter wraps") {
    run_bench([](Bench& bench) {
        constexpr std::uint32_t kDayMs = 86'400'000;
        bench.pass();
        CHECK_FALSE(bench.part.age_ms(ot3::board::now_ms()).has_value());
        bench.hear(packet_with(2'150, 1));
        const std::uint32_t start_ms = ot3::board::now_ms();
        for (std::uint32_t day = 1; day <= 60; ++day) {
            const std::uint32_t now_ms = start_ms + (day * kDayMs);
            bench.part.pass(now_ms, bench.source, bench.address);
            CHECK(bench.part.age_ms(now_ms).value_or(0) / kDayMs == std::min(day, 24U));
        }
    });
}

TEST_CASE("another address or none: the old value does not count any more") {
    run_bench([](Bench& bench) {
        bench.pass();
        bench.hear(packet_with(2'150, 1));
        bench.address = "a4:c1:38:12:34:57";
        bench.pass();
        CHECK_FALSE(bench.reading().ready);
        bench.hear(packet_with(1'900, 1, 0x57));
        CHECK(bench.reading().value_c == 19.0F);
        bench.address = "";
        bench.pass();
        CHECK_FALSE(bench.reading().ready);
        bench.run_for(181'000);
        CHECK(bench.has_failed());
    });
}
