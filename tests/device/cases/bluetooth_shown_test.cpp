// What web page and MQTT get of the Bluetooth thermometer, and the search that the page starts: from the packet on the
// air through the application to the text of the answer. Expected values: specs/03c, 4.3; specs/03d, 4.3; specs/05b.
#include <doctest/doctest.h>

#include <array>
#include <cctype>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

#include "cases/bluetooth_bench.h"
#include "cases/unit_bench.h"
#include "json_printer.h"
#include "ot3/board/time.h"
#include "ot3/mqtt_live.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"
#include "state_answers.h"

namespace {

using ot3::board::now_ms;
using ot3::board::wait_ms;
using ot3::device_test::kAddress;
using ot3::device_test::kPassMs;
using ot3::device_test::packet_with;
using ot3::device_test::UnitBench;
using ot3::mqtt::LiveValues;
using ot3::network::MainLoop;
using ot3::settings::Id;
using ot3::sim::Board;

constexpr std::uint32_t kDayMs = 86'400'000;
constexpr int kBluetooth = 2;  // setting `tempSource`

class NoBuiltinSensor final : public ot3::control::BuiltinSensorPort {
    [[nodiscard]] bool initialise() override { return false; }
    [[nodiscard]] bool start_measurement() override { return false; }
    [[nodiscard]] ot3::control::RawMeasurement read_measurement() override { return {}; }
};

/// The unit with the part of the main loop that belongs to the room temperature.
class Unit {
public:
    Unit(Board& board, bool radio_starts) : board_(board) {
        bench_.bluetooth.set_up();
        if (radio_starts) {
            bench_.bluetooth.start_radio();
        }
        bench_.start();
    }
    ot3::settings::Settings& settings() { return bench_.values; }
    void choose(std::string_view address) {
        bench_.values.set<Id::TempSource>(kBluetooth);
        REQUIRE(bench_.values.set(Id::BleSensorAddr, address));
        pass();
    }
    void pass() {
        const auto wanted = ot3::app::control_settings(bench_.values);
        bench_.bluetooth.pass(now_ms(), wanted.sensors.room_source, bench_.values.get<Id::BleSensorAddr>());
        const ot3::control::SourceReadings readings{.ble = bench_.bluetooth.reading(now_ms()), .boiler = {}};
        static_cast<void>(bench_.room.sensors().run(now_ms(), wanted, true, readings, builtin_));
        wait_ms(kPassMs);
    }
    void run_for(std::uint32_t milliseconds) {
        const std::uint32_t start_ms = now_ms();
        while (now_ms() - start_ms < milliseconds) {
            pass();
        }
    }
    void hear(const ot3::sim::Broadcast& packet) {
        board_.radio().send(packet);
        pass();
        pass();
    }
    /// An answer of the web server, without white space.
    std::string page(void (*write)(ot3::network::JsonPrinter&, const ot3::settings::Settings&,
                                   const ot3::network::Readings&)) {
        std::string text;
        CHECK(bench_.unit().in_main_loop([&](MainLoop& main) {
            ot3::network::Readings readings;
            main.read(readings);
            std::array<char, 4096> buffer{};
            ot3::network::JsonPrinter json(buffer);
            json.open_object();
            write(json, main.settings(), readings);
            json.close_object();
            text = json.result().value_or("too long");
        }));
        std::erase_if(text, [](unsigned char character) { return std::isspace(character) != 0; });
        return text;
    }
    bool shows(std::string_view part) {
        return page(ot3::network::write_system_status).find(part) != std::string::npos;
    }
    LiveValues live() {
        LiveValues values;
        CHECK(bench_.unit().in_main_loop([&](MainLoop& main) { main.read(values); }));
        return values;
    }
    bool start_scan() {
        bool has_started = false;
        CHECK(bench_.unit().in_main_loop([&](MainLoop& main) { has_started = main.start_bluetooth_scan(); }));
        return has_started;
    }

private:
    Board& board_;
    UnitBench bench_;
    NoBuiltinSensor builtin_;
};

/// `radio_starts`: false for a radio whose start never returns.
void with_unit(const std::function<void(Board&, Unit&)>& body, bool radio_starts = true) {
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    Board board(kernel);
    bool finished = false;
    kernel.start_main([&] {
        const auto unit = std::make_unique<Unit>(board, radio_starts);
        body(board, *unit);
        finished = true;
        wait_ms(kDayMs);  // the host still has packets for the unit
    });
    kernel.run_until(kDayMs);
    CHECK(finished);
}

}  // namespace

TEST_CASE("the page shows battery, signal, loss and age of the Bluetooth thermometer") {
    with_unit([](Board& /*board*/, Unit& unit) {
        unit.choose(kAddress);
        CHECK(unit.shows(R"("sensorType":"Bluetooth","sensorState":"Waiting...","sensorLastSeen":0,)"));
        CHECK(unit.shows(R"("bleSensorRssi":0,"bleSensorBatt":"--","bleSensorLoss":"--")"));
        unit.hear(packet_with(2'150, 1));
        unit.hear(packet_with(2'150, 3));  // number 2 is lost
        CHECK(unit.shows(R"("sensorState":"OK","sensorLastSeen":0,)"));
        CHECK(unit.shows(R"_("bleSensorRssi":-60,"bleSensorBatt":"2950mV;77%","bleSensorLoss":"33%(2/1)")_"));
        unit.run_for(12'000);
        CHECK(unit.shows(R"("sensorState":"OK","sensorLastSeen":12,)"));
    });
}

TEST_CASE("F12: the page shows the battery of a thermometer that tells only the percent, also 0 %") {
    with_unit([](Board& /*board*/, Unit& unit) {
        unit.choose(kAddress);
        for (const int percent : {80, 0}) {
            unit.hear({
                .address = {0xA4, 0xC1, 0x38, 0x12, 0x34, 0x56},
                .rssi_dbm = -60,
                .data = {0x0E, 0x16, 0xD2, 0xFC, 0x40, 0x00, static_cast<std::uint8_t>(100 - percent), 0x01,
                         static_cast<std::uint8_t>(percent), 0x02, 0x66, 0x08, 0x03, 0x8A, 0x13},  // BTHome: 21.5 C
            });
            CAPTURE(percent);
            CHECK(unit.shows(R"("bleSensorBatt":")" + std::to_string(percent) + R"(%",)"));
        }
    });
}

TEST_CASE("F12: the page names a thermometer that only repeats its last packet, until it sends another one") {
    with_unit([](Board& /*board*/, Unit& unit) {
        constexpr std::uint32_t kBetweenPacketsMs = 60'000;
        unit.choose(kAddress);
        unit.hear(packet_with(2'150, 1));
        const auto repeat_for = [&unit](std::uint32_t minutes) {
            for (std::uint32_t minute = 0; minute < minutes; ++minute) {
                unit.run_for(kBetweenPacketsMs);
                unit.hear(packet_with(2'150, 2));
            }
        };
        repeat_for(30);  // the first of them has another counter, so it is 29 minutes
        CHECK(unit.shows(R"("sensorState":"OK")"));
        CHECK_FALSE(unit.shows("thermometerRepeats"));
        repeat_for(2);
        CHECK(unit.shows(R"("sensorState":"FAILED")"));
        CHECK(unit.shows(R"("thermometerRepeats":true)"));
        unit.hear(packet_with(2'150, 3));
        CHECK(unit.shows(R"("sensorState":"OK")"));
        CHECK_FALSE(unit.shows("thermometerRepeats"));
    });
}

TEST_CASE("the age goes on when the thermometer has failed, and starts again with another address") {
    with_unit([](Board& /*board*/, Unit& unit) {
        unit.choose(kAddress);
        unit.hear(packet_with(2'150, 1));
        unit.run_for(1'000'000);
        CHECK(unit.shows(R"("sensorState":"FAILED","sensorLastSeen":1000,)"));
        CHECK_FALSE(unit.live().bluetooth->connected);
        unit.hear(packet_with(2'150, 2));
        CHECK(unit.shows(R"("sensorState":"OK","sensorLastSeen":0,)"));
        unit.run_for(5'000);
        unit.choose("a4:c1:38:12:34:57");
        CHECK(unit.shows(R"("sensorState":"Waiting...","sensorLastSeen":0,)"));
        CHECK_FALSE(unit.live().bluetooth->last_seen_s.has_value());
        unit.run_for(5'000);
        CHECK(unit.shows(R"("sensorLastSeen":0,)"));
    });
}

TEST_CASE("the age that the page shows is that of the chosen source") {
    with_unit([](Board& /*board*/, Unit& unit) {
        unit.choose(kAddress);
        unit.hear(packet_with(2'150, 1));
        unit.run_for(5'000);
        unit.settings().set<Id::TempSource>(1);  // by MQTT, where nothing has come
        unit.pass();
        CHECK(unit.shows(R"("sensorType":"MQTT","sensorState":"Waiting...","sensorLastSeen":0,)"));
        unit.choose(kAddress);
        CHECK(unit.shows(R"("sensorType":"Bluetooth","sensorState":"Waiting...","sensorLastSeen":5,)"));
    });
}

TEST_CASE("MQTT gets all values of the thermometer while it is the source, and nothing of it otherwise") {
    with_unit([](Board& /*board*/, Unit& unit) {
        unit.pass();
        CHECK_FALSE(unit.live().bluetooth.has_value());
        unit.choose(kAddress);
        REQUIRE(unit.live().bluetooth.has_value());
        CHECK_FALSE(unit.live().bluetooth->connected);
        unit.hear(packet_with(-250, 1));
        unit.hear(packet_with(-250, 3));
        unit.run_for(3'000);
        const auto report = unit.live().bluetooth;
        REQUIRE(report.has_value());
        CHECK(report->connected);
        CHECK(report->temperature_c == -2.5F);
        CHECK(report->humidity_percent == 55U);
        CHECK(report->battery_mv == 2'950U);
        CHECK(report->battery_percent == 77U);
        CHECK(report->rssi_dbm == -60);
        CHECK(report->packet_loss_percent == 33U);
        CHECK(report->last_seen_s == 3U);
        unit.settings().set<Id::TempSource>(0);
        unit.pass();
        CHECK_FALSE(unit.live().bluetooth.has_value());
    });
}

TEST_CASE("the page starts a search, sees what it finds and when it ends, whatever the room source is") {
    for (const int source : {0, kBluetooth}) {
        CAPTURE(source);
        with_unit([source](Board& /*board*/, Unit& unit) {
            unit.settings().set<Id::TempSource>(source);
            unit.pass();
            const auto list = [&unit] { return unit.page(ot3::network::write_scan_results); };
            CHECK(list() == R"({"scanning":false,"empty":true})");
            REQUIRE(unit.start_scan());
            CHECK_FALSE(unit.start_scan());
            CHECK(list() == R"({"scanning":true,"empty":true})");
            unit.hear(packet_with(1'900, 7, 0x57));
            const std::string found = R"("empty":false,"devices":[{"Address":"a4:c1:38:12:34:57","Temperature":19)";
            CHECK(list().starts_with(R"({"scanning":true,)" + found));
            CHECK(list().ends_with(R"(,"Humid":55,"BatteryLevel":77,"BatteryMv":2950,"Rssi":-60}]})"));
            unit.run_for(31'000);
            CHECK(list().starts_with(R"({"scanning":false,)" + found));
            CHECK(unit.start_scan());
            CHECK(list() == R"({"scanning":true,"empty":true})");
        });
    }
}

TEST_CASE("without a radio the page starts no search, and page and MQTT show no value") {
    for (const bool radio_starts : {true, false}) {
        CAPTURE(radio_starts);
        with_unit(
            [](Board& board, Unit& unit) {
                board.radio().set_answering(false);
                unit.choose(kAddress);
                CHECK_FALSE(unit.start_scan());
                unit.run_for(181'000);
                CHECK(unit.shows(R"("sensorState":"FAILED","sensorLastSeen":0,)"));
                CHECK(unit.shows(R"("bleSensorBatt":"--","bleSensorLoss":"--")"));
                CHECK_FALSE(unit.live().bluetooth->connected);
            },
            radio_starts);
    }
}
