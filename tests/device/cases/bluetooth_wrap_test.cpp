// The Bluetooth thermometer over hours of silence and across the wrap of the millisecond counter, in the whole device
// program: every run must be the same as one far from the wrap, and that one must do what specs/05b, 7.1, 7.4 and 7.5
// say. Once with a thermometer that is only listened to, once with one that is read over a connection.
#include <doctest/doctest.h>

#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

#include "cases/bluetooth_bench.h"
#include "cases/long_run.h"

namespace {

using ot3::device_test::all_of;
using ot3::device_test::asked_for;
using ot3::device_test::check_across_the_wrap;
using ot3::device_test::count;
using ot3::device_test::kAddress;
using ot3::device_test::kPid;
using ot3::device_test::Lines;
using ot3::device_test::note_values;
using ot3::device_test::packet_with;
using ot3::device_test::Prepare;
using ot3::device_test::prepare_heating;
using ot3::device_test::run_application;
using ot3::device_test::seconds_of;
using ot3::device_test::started_before_the_wrap;
using ot3::device_test::time_of;
using ot3::device_test::Visits;
using ot3::sim::Board;
using Fault = ot3::sim::StockThermometer::Fault;
using Texts = std::vector<std::string>;

constexpr std::uint8_t kBluetooth = 2;
constexpr const char* kReset = "ble_hs_sched_reset";
constexpr double kPacketEveryMs = 10'000;
constexpr double kHourMs = 3'600'000;

/// 19.5 °C in the room with a target of 21, from the thermometer. The built-in sensor would not heat.
void prepare_bluetooth(Board& board) {
    prepare_heating(board, kPid, kBluetooth);
    board.connect_aht20(23.0F);
    board.break_panel();  // drawing takes most of the time of a simulation
    auto& settings = board.flash_namespace("ot-thermostat");
    ot3::sim::FlashEntry address{.type = 's', .content = {kAddress.begin(), kAddress.end()}};
    address.content.push_back(0);
    settings["bleSensorAddr"] = address;
    board.radio().lose_no_packets();
}

/// How long nothing comes from the thermometer, and when the counter begins again. With several moments every run is
/// compared with one far from the wrap; the long silence runs once, across the wrap, because hours take long here too.
struct Silence {
    double length_ms;
    std::vector<double> lefts_ms;
};

Lines run(const Prepare& prepare, double end_ms, const Silence& silence) {
    const auto last_ms = static_cast<std::uint32_t>(end_ms);
    if (silence.lefts_ms.size() == 1) {
        return run_application(started_before_the_wrap(prepare, silence.lefts_ms.front()), last_ms);
    }
    return check_across_the_wrap(prepare, last_ms, silence.lefts_ms);
}

/// A packet every 10 s, the last one before `to_ms`.
void send_packets(Board& board, double from_ms, double to_ms) {
    std::uint8_t counter = 0;
    for (double time_ms = from_ms; time_ms < to_ms; time_ms += kPacketEveryMs) {
        ++counter;
        board.kernel().at(time_ms, [&board, counter] { board.radio().send(packet_with(1'950, counter)); });
    }
}

/// The stock firmware, which gives its value only over a connection: 19.5 °C, 45 %, 2,987 mV.
void connect_stock_thermometer(Board& board, std::initializer_list<double> packets_ms) {
    const ot3::sim::Broadcast packet{
        .address = {0xA4, 0xC1, 0x38, 0x12, 0x34, 0x56},
        .rssi_dbm = -60,
        .data = {0x02, 0x01, 0x06, 0x11, 0x16, 0x95, 0xFE, 0x50, 0x51, 0x52, 0x53,
                 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5A, 0x5B, 0x5C, 0x5D},
    };
    board.radio().link().thermometer() = {.address = packet.address, .value = {0x9E, 0x07, 0x2D, 0xAB, 0x0B}};
    for (const double time_ms : packets_ms) {
        board.kernel().at(time_ms, [&board, packet] { board.radio().send(packet); });
    }
}

void note_at(Visits& visits, std::initializer_list<double> times_ms) {
    for (const double time_ms : times_ms) {
        visits.at(time_ms, note_values);
    }
}

/// "searching" or "done", with the number of thermometers found.
void note_search(ot3::network::Unit& unit) {
    static ot3::network::Readings readings;
    static_cast<void>(unit.in_main_loop([](ot3::network::MainLoop& main) {
        readings = {};
        main.read(readings);
        const std::string state = readings.bluetooth_scan.running ? "searching " : "done ";
        ot3::sim::Kernel::current().record("search",
                                           {{"state", state + std::to_string(readings.bluetooth_scan.found.size())}});
    }));
}

void start_search(ot3::network::Unit& unit) {
    static_cast<void>(unit.in_main_loop([](ot3::network::MainLoop& main) {
        ot3::sim::Kernel::current().record("start_search", {{"ok", main.start_bluetooth_scan() ? 1 : 0}});
    }));
}

Texts searches(const Lines& trace) {
    Texts found;
    for (const std::string& line : trace) {
        const std::string name = R"("call": "search", "state": ")";
        if (const std::size_t start = line.find(name); start != std::string::npos) {
            const std::size_t from = start + name.size();
            found.push_back(line.substr(from, line.find('"', from) - from));
        }
    }
    return found;
}

}  // namespace

// Its values come every 10 s, so it has failed 90 s after the last one (specs/05b, 7.4).
TEST_CASE("a broadcasting thermometer is silent for 10 minutes or 2 hours, and the counter begins again meanwhile") {
    constexpr double kSilentMs = 300'000;
    for (const Silence& silence : {Silence{600'000, {150'000, 299'000, 384'900, 600'000, kSilentMs + 600'100}},
                                   Silence{2 * kHourMs, {4'000'000}}}) {
        CAPTURE(silence.length_ms);
        const double back_ms = kSilentMs + silence.length_ms;
        const double end_ms = back_ms + 60'000;
        const Prepare prepare = [back_ms, end_ms](Board& board) {
            prepare_bluetooth(board);
            send_packets(board, 15'000, kSilentMs);  // the last one at 295 s
            send_packets(board, back_ms, end_ms);
            Visits visits;
            note_at(visits, {290'000, 383'000, 387'000, back_ms - 1'000, back_ms + 1'000, end_ms - 2'000});
            visits.add_to(board);
        };
        const Lines trace = run(prepare, end_ms, silence);
        CHECK(all_of(trace, "sensorState") ==
              Texts{R"("OK")", R"("OK")", R"("FAILED")", R"("FAILED")", R"("OK")", R"("OK")"});
        const std::vector<long> ages_s = seconds_of(trace, "sensorLastSeen");
        REQUIRE(ages_s.size() == 6);
        const auto silent_s = static_cast<long>(silence.length_ms / 1'000);
        CHECK(ages_s[3] >= silent_s + 3);  // from 295 s to 1 s before the next packet, and a visit comes every 250 ms
        CHECK(ages_s[3] <= silent_s + 5);
        CHECK(ages_s[4] <= 2);
        CHECK(asked_for(trace, 30'000, 380'000) == "heat");
        CHECK(asked_for(trace, 392'000, back_ms) == "no heat");
        CHECK(asked_for(trace, back_ms + 6'000, end_ms) == "heat");
        CHECK(count(trace, kReset) == 0);
    }
}

// A read every 120 s, a failed one again after 5 s; it has failed 240 s after the last value (specs/05b, 7.4, 7.5).
TEST_CASE("a thermometer with a connection is out of reach for 10 minutes or 2 hours, and the counter begins again") {
    constexpr double kAwayMs = 600'000;
    for (const Silence& silence : {Silence{600'000, {300'000, 618'000, 739'000, 900'000, kAwayMs + 603'000}},
                                   Silence{2 * kHourMs, {3'000'000}}}) {
        CAPTURE(silence.length_ms);
        const double back_ms = kAwayMs + silence.length_ms;
        const double end_ms = back_ms + 200'000;
        const Prepare prepare = [back_ms, end_ms](Board& board) {
            prepare_bluetooth(board);
            connect_stock_thermometer(board, {15'000});
            board.kernel().at(kAwayMs, [&board] { board.radio().link().thermometer().fault = Fault::OutOfReach; });
            board.kernel().at(back_ms, [&board] { board.radio().link().thermometer().fault = Fault::None; });
            Visits visits;
            note_at(visits, {590'000, 725'000, 750'000, back_ms - 1'000, back_ms + 20'000, end_ms - 2'000});
            visits.add_to(board);
        };
        const Lines trace = run(prepare, end_ms, silence);
        CHECK(all_of(trace, "sensorState") ==
              Texts{R"("OK")", R"("OK")", R"("FAILED")", R"("FAILED")", R"("OK")", R"("OK")"});
        CHECK(asked_for(trace, 30'000, 725'000) == "heat");
        CHECK(asked_for(trace, 755'000, back_ms) == "no heat");
        CHECK(asked_for(trace, back_ms + 25'000, end_ms) == "heat");
        CHECK(count(trace, kReset) == 0);
    }
}

// A refused scan is tried again after 1 s; that is our choice.
TEST_CASE("a scan is refused while the counter begins again: it is tried again a second later") {
    constexpr std::uint32_t kEndMs = 90'000;
    const Prepare prepare = [](Board& board) {
        prepare_bluetooth(board);
        send_packets(board, 15'000, kEndMs);
        board.kernel().at(60'000, [&board] { board.radio().refuse_scans(1); });
    };
    std::vector<double> scans_ms;
    for (const std::string& line : run_application(prepare, kEndMs)) {
        if (line.find(R"("call": "ble_gap_disc",)") != std::string::npos && time_of(line) > 60'000) {
            scans_ms.push_back(time_of(line));
        }
    }
    REQUIRE(scans_ms.size() >= 2);
    const double refused_ms = scans_ms[0];
    CHECK(scans_ms[1] - refused_ms >= 1'000);
    CHECK(scans_ms[1] - refused_ms <= 1'100);
    check_across_the_wrap(prepare, kEndMs, {refused_ms, refused_ms + 1, refused_ms + 500, refused_ms + 999});
}

// It takes 30 s; if the radio does not report its end it is given up after 31 s (specs/05b, 7.1).
TEST_CASE("the user searches while the counter begins again: it ends in its time and the thermometer goes on") {
    constexpr double kStartMs = 60'000;
    constexpr std::uint32_t kEndMs = 260'000;
    for (const bool has_connection : {false, true}) {
        for (const bool loses_end : {false, true}) {
            CAPTURE(has_connection);
            CAPTURE(loses_end);
            const Prepare prepare = [has_connection, loses_end](Board& board) {
                prepare_bluetooth(board);
                if (has_connection) {
                    connect_stock_thermometer(board, {15'000, kStartMs + 5'000, kStartMs + 35'000});
                } else {
                    send_packets(board, 15'000, kEndMs);
                }
                board.kernel().at(kStartMs + 12'000, [&board] { board.radio().send(packet_with(2'000, 1, 0x57)); });
                if (loses_end) {
                    board.kernel().at(kStartMs - 100, [&board] { board.radio().lose_ends(); });  // for scans that start
                }
                Visits visits;
                visits.at(kStartMs, start_search);
                visits.at(kStartMs + 29'000, note_search);
                visits.at(kStartMs + 30'600, note_search);
                visits.at(kStartMs + 32'000, note_search);
                note_at(visits, {kStartMs + 45'000, kEndMs - 2'000});
                visits.add_to(board);
            };
            const Lines usual = check_across_the_wrap(
                prepare, kEndMs, {kStartMs - 500, kStartMs + 10'000, kStartMs + 30'000, kStartMs + 31'000});
            CHECK(count(usual, R"("start_search", "ok": 1)") == 1);
            CHECK(searches(usual) == Texts{"searching 2", loses_end ? "searching 2" : "done 2", "done 2"});
            CHECK(all_of(usual, "sensorState") == Texts{R"("OK")", R"("OK")"});
            CHECK(asked_for(usual, 30'000, kEndMs) == "heat");
            CHECK(count(usual, kReset) == 0);
        }
    }
}
