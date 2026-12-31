// F04: the whole program tells the page and the broker the value of the built-in sensor while another sensor is the
// source, from the answer of the chip to the text of /system-status and to the values for the state message. While it
// is the source itself, the page has it in the usual fields only.
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "cases/crash_starts.h"
#include "cases/long_run.h"
#include "json_printer.h"
#include "ot3/mqtt_availability.h"
#include "ot3/mqtt_live.h"
#include "ot3/network/unit.h"
#include "scenarios.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "state_answers.h"

namespace {

using ot3::device_test::all_of;
using ot3::device_test::kBuiltin;
using ot3::device_test::kPushed;
using ot3::device_test::run_application;
using ot3::device_test::send_command;
using ot3::device_test::set_heating;
using ot3::device_test::Visits;
using ot3::sim::Board;

constexpr std::uint8_t kBluetooth = 2;
constexpr std::uint8_t kExternal = 3;

/// "SensorInt" is what the page is told, "broker" what goes into the state message. "available": whether Home Assistant
/// is told that there is a value; "fallback": whether the sensor stands in for the chosen one; 1 is yes.
void note_status(ot3::network::Unit& unit) {
    std::string text;
    std::string broker = "-";
    bool is_available = false;
    bool stands_in = false;
    static_cast<void>(unit.in_main_loop([&](ot3::network::MainLoop& main) {
        const auto readings = std::make_unique<ot3::network::Readings>();
        main.read(*readings);
        std::array<char, 4096> buffer{};
        ot3::network::JsonPrinter json(buffer);
        json.open_object();
        ot3::network::write_system_status(json, main.settings(), *readings);
        json.close_object();
        text = json.result().value_or("too long");
        const auto live = std::make_unique<ot3::mqtt::LiveValues>();
        main.read(*live);
        if (live->builtin_c.has_value()) {
            broker = std::to_string(*live->builtin_c);
        }
        const ot3::mqtt::Availability online = ot3::mqtt::availability_of(main.settings(), *live, {});
        is_available = online.test(static_cast<std::size_t>(ot3::mqtt::Group::Builtin));
        stands_in = live->room_fallback;
    }));
    std::erase_if(text, [](char character) { return character == '\r' || character == '\n' || character == ' '; });
    ot3::sim::Kernel::current().record(
        "values",
        {{"text", text}, {"broker", broker}, {"available", is_available ? 1 : 0}, {"fallback", stands_in ? 1 : 0}});
}

/// In tenths of a degree, "-" where there is no value.
using Tenths = std::vector<std::string>;
using Texts = std::vector<std::string>;
struct Told {
    Tenths page;
    Tenths broker;
    Texts available;
};

/// The values of this field in the notes, "-" where it is missing.
Texts texts_of(const ot3::device_test::Lines& trace, const std::string& key) {
    Texts values = all_of(trace, key);
    for (std::string& text : values) {
        std::erase_if(text, [](char character) { return character == '"' || character == ' '; });
    }
    return values;
}

Tenths tenths_of(const ot3::device_test::Lines& trace, const std::string& key) {
    Tenths values = texts_of(trace, key);
    for (std::string& text : values) {
        if (text != "-") {
            text = std::to_string(std::lround(std::stod(text) * 10.0));
        }
    }
    return values;
}

/// With an offset of 1 K.
void prepare_source(Board& board, std::uint8_t source) {
    constexpr std::uint8_t kOneKelvin = 20;
    set_heating(board, source, false);
    board.flash_namespace("ot-thermostat")["IntSensOffs"] = {.type = 'b', .content = {kOneKelvin}};
}

/// What is told at 40, 150 and 200 s. The bus of the sensor breaks after 60 s, and a value
/// counts for 120 s.
Told told(std::uint8_t source, bool has_sensor) {
    constexpr double kBreaksMs = 60'000;
    const auto prepare = [=](Board& board) {
        prepare_source(board, source);
        if (has_sensor) {
            board.connect_aht20(23.5F);
        }
        board.break_i2c_at(kBreaksMs);
        Visits().at(40'000, note_status).at(150'000, note_status).at(200'000, note_status).add_to(board);
    };
    const auto trace = run_application(prepare, 205'000);
    return {.page = tenths_of(trace, "SensorInt"),
            .broker = tenths_of(trace, "broker"),
            .available = texts_of(trace, "available")};
}

}  // namespace

TEST_CASE("F04: page and broker are told the built-in sensor beside every other source, until its value is 120 s old") {
    for (const std::uint8_t source : {kPushed, kBluetooth}) {
        CAPTURE(source);
        const Told values = told(source, true);
        CHECK(values.page == Tenths{"245", "245", "-"});
        CHECK(values.broker == Tenths{"245", "245", "-"});
        CHECK(values.available == Texts{"1", "1", "0"});
    }
    const Told beside_wired = told(kExternal, true);  // the setting is the offset of that one then
    CHECK(beside_wired.page == Tenths{"235", "235", "-"});
    CHECK(beside_wired.broker == Tenths{"235", "235", "-"});
}

TEST_CASE("F04: the page gets nothing more while the built-in sensor is the source itself, or if the unit has none") {
    const Tenths nothing{"-", "-", "-"};
    const Told as_source = told(kBuiltin, true);
    CHECK(as_source.page == nothing);
    CHECK(as_source.broker == Tenths{"245", "245", "-"});
    const Told without_sensor = told(kBluetooth, false);
    CHECK(without_sensor.page == nothing);
    CHECK(without_sensor.broker == nothing);
    CHECK(without_sensor.available == Texts(3, "0"));
}

TEST_CASE("F04: the broker is told the built-in sensor without a gap while the source is changed") {
    const auto prepare = [](Board& board) {
        prepare_source(board, kBuiltin);
        board.connect_aht20(23.5F);
        Visits visits;
        visits.at(40'000, note_status);
        double time_ms = 40'000;
        for (const char* source : {"MQTT", "Bluetooth", "BuiltIn"}) {
            visits.at(time_ms + 1'000, send_command("tempSource", source));
            visits.at(time_ms + 2'000, note_status).at(time_ms + 20'000, note_status);
            time_ms += 20'000;
        }
        visits.add_to(board);
    };
    const auto trace = run_application(prepare, 105'000);
    CHECK(tenths_of(trace, "SensorInt") == Tenths{"-", "245", "245", "245", "245", "-", "-"});
    CHECK(tenths_of(trace, "broker") == Tenths(7, "245"));
    CHECK(texts_of(trace, "available") == Texts(7, "1"));
}

TEST_CASE("F04: while the built-in sensor stands in for the chosen one (F01), the broker is told the same value") {
    constexpr double kMinuteMs = 60'000;
    const auto prepare = [](Board& board) {
        prepare_source(board, kPushed);  // and nobody sends a room temperature
        board.connect_aht20(23.5F);
        board.flash_namespace("nvs1/ot3")["sensorFallback"] = {.type = 'b', .content = {1}};
        Visits().at(5 * kMinuteMs, note_status).at(20 * kMinuteMs, note_status).add_to(board);
    };
    const auto trace = run_application(prepare, 21 * 60'000);
    CHECK(texts_of(trace, "fallback") == Texts{"0", "1"});
    CHECK(tenths_of(trace, "broker") == Tenths{"245", "245"});
    CHECK(texts_of(trace, "available") == Texts(2, "1"));
}
