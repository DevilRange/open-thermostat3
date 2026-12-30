#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <limits>
#include <string>

#include "live_message.h"
#include "ot3/deviations.h"
#include "ot3/ot_answers.h"
#include "ot3/ot_data_id.h"
#include "ot3/ot_frame.h"
#include "ot3/settings_requests.h"
#include "settings_bench.h"
#include "short_text.h"
#include "vectors.h"
#include "web_bench.h"

namespace {

using namespace ot3::test;
using ot3::json::Value;
using ot3::network::Decimals;
using ot3::network::HybridAction;
using ot3::schedule::HoldMode;
using ot3::settings::Id;

const Value& vectors() {
    static const Value kVectors = load_vectors("03-http.json");
    return kVectors;
}

TEST_CASE("numbers in texts are rounded as printf does it") {
    const auto text = [](float value, Decimals decimals) {
        return std::string(ot3::network::number_text(value, decimals).view());
    };
    CHECK(text(20.456F, Decimals::One) == "20.5");
    CHECK(text(20.25F, Decimals::One) == "20.2");
    CHECK(text(20.75F, Decimals::One) == "20.8");
    CHECK(text(0.05F, Decimals::Two) == "0.05");
    CHECK(text(-0.996F, Decimals::Two) == "-1.00");
    CHECK(text(-0.04F, Decimals::One) == "-0.0");
    CHECK(text(-200.5F, Decimals::None) == "-200");
    CHECK(text(9'999'999.0F, Decimals::Two) == "9999999.00");
    CHECK(text(std::numeric_limits<float>::quiet_NaN(), Decimals::One) == "nan");
    CHECK(text(std::numeric_limits<float>::infinity(), Decimals::One) == "nan");
    CHECK(text(std::numeric_limits<float>::max(), Decimals::One) == "nan");
    CHECK(ot3::network::number_text(std::numeric_limits<std::uint32_t>::max()).view() == "4294967295");
}

TEST_CASE("B158: /hold reads temp and minutes like the numbers of /api/set") {
    struct Sent {
        std::string_view body;
        std::string_view answer;
        std::uint32_t minutes = 0;
    };
    constexpr auto kSent = std::to_array<Sent>({
        {R"({"mode":"boost","minutes":22.5})", "OK", 23},
        {R"({"mode":"boost","minutes":0.4})", "OK", 1},
        {R"({"mode":"boost","minutes":null})", "OK", 0},
        {R"({"mode":"away","minutes":999999})", "OK", 129600},
        {R"({"mode":"off","temp":"x","minutes":-1})", "OK", 0},
        {R"({"mode":"away","temp":"x","minutes":"y"})", "temp is not a valid number; nothing was changed"},
        {R"({"mode":"away","minutes":"y"})", "minutes is not a valid number; nothing was changed"},
        {R"({"mode":"away","minutes":-1})", "minutes should be 0 or more; nothing was changed"},
        {R"({"mode":"party"})", "invalid mode"},
    });
    for (const Sent& sent : kSent) {
        CAPTURE(sent.body);
        WebBench bench;
        const Answer answer = bench.post("/hold", sent.body);
        const bool is_taken = sent.answer == "OK";
        CHECK(answer.status == (is_taken ? 200 : 400));
        CHECK(answer.text == sent.answer);
        CHECK(bench.unit.hold_wanted.has_value() == is_taken);
        CHECK(bench.unit.hold_wanted.value_or(ot3::schedule::HoldRequest{}).minutes == sent.minutes);
    }
}

TEST_CASE("requests of 03-http.json: hold and Hybrid actions") {
    std::size_t runs = 0;
    for (const Value& run : vectors()["requests"].items()) {
        const std::string& path = run["url"].text();
        if (path != "/hold" && path != "/algo-action") {
            continue;
        }
        WebBench bench(kOriginalWeb);
        const std::string body = to_json(run["body"]);
        CAPTURE(body);
        const Answer answer = bench.post(path, body);
        CHECK(run["status"].text().starts_with(std::to_string(answer.status)));
        CHECK(answer.text == run["text"].text());
        CHECK((bench.unit.hold_wanted.has_value() || bench.unit.hybrid_action.has_value()) == (answer.status == 200));
        ++runs;
    }
    CHECK(runs == 11);
}

TEST_CASE("/hold hands over mode, temperature and minutes; a refusal is told") {
    WebBench bench;
    CHECK(bench.post("/hold", R"({"mode":"away","temp":15.5,"minutes":90})").status == 200);
    REQUIRE(bench.unit.hold_wanted.has_value());
    CHECK(bench.unit.hold_wanted->mode == HoldMode::Away);
    CHECK(bench.unit.hold_wanted->temperature_c == 15.5F);
    CHECK(bench.unit.hold_wanted->minutes == 90);
    CHECK(bench.post("/hold", R"({"mode":"boost")").status == 400);
    CHECK(bench.unit.hold_wanted->mode == HoldMode::Away);
    bench.unit.refuses = true;
    const Answer answer = bench.post("/hold", R"({"mode":"boost"})");
    CHECK(answer.status == 400);
    CHECK(answer.text == "hold not available (cool mode or unusable setpoint)");
}

TEST_CASE("/algo-action: every action, and one that cannot start") {
    WebBench bench;
    const std::array kKnown = {
        std::pair{"calibrate", HybridAction::Calibrate}, std::pair{"cancel", HybridAction::Cancel},
        std::pair{"reset", HybridAction::ForgetLearned}, std::pair{"legionella", HybridAction::HeatWater}};
    for (const auto& [name, action] : kKnown) {
        CHECK(bench.post("/algo-action", R"({"action":")" + std::string(name) + "\"}").status == 200);
        CHECK(bench.unit.hybrid_action == action);
    }
    bench.unit.refuses = true;
    CHECK(bench.post("/algo-action", R"({"action":"calibrate"})").text == "Error: calibration cannot start now");
}

TEST_CASE("the search for thermometers") {
    WebBench bench;
    CHECK(bench.post("/start-scan", "{}").status == 200);
    CHECK(bench.unit.scan_started);
    bench.unit.refuses = true;
    CHECK(bench.post("/start-scan", "{}").text == "Bluetooth does not work");
    bench.unit.readings.bluetooth_scan.running = true;
    CHECK(bench.post("/start-scan", "{}").text == "already in scan mode");

    const std::array<ot3::sensors::FoundThermometer, 2> found = {{
        {.address = {{0xA4, 0xC1, 0x38, 0x01, 0x02, 0xFF}},
         .values = {.temperature_c = 20.7F, .humidity_percent = 46, .battery_mv = 2820, .battery_percent = 77},
         .rssi_dbm = -61},
        {.address = {{0xA4, 0xC1, 0x38, 0, 0, 0}}, .rssi_dbm = -84, .is_connectable = true},
    }};
    bench.unit.readings.bluetooth_scan = {.running = true, .found = found};
    const Value answer = ot3::json::parse(bench.get("/last-scan-results").text);
    CHECK(answer["scanning"].number() == 1);
    CHECK(answer["empty"].number() == 0);
    REQUIRE(answer["devices"].size() == 2);
    const Value& first = answer["devices"][0];
    CHECK(first["Address"].text() == "a4:c1:38:01:02:ff");
    CHECK(first["Temperature"].number() == doctest::Approx(20.7));
    CHECK(first["Humid"].number() == 46);
    CHECK(first["BatteryLevel"].number() == 77);
    CHECK(first["BatteryMv"].number() == 2820);
    CHECK(first["Rssi"].number() == -61);
    CHECK(answer["devices"][1]["Rssi"].number() == -84);
}

TEST_CASE("/algo-state: the text of the state (spec 04b, 4.8)") {
    WebBench bench;
    const auto state = [&bench] { return ot3::json::parse(bench.get("/algo-state").text)["state"].text(); };
    CHECK(state() == "ff+trim | idle | ff=nan trim=0.00 tset=10.0 dm=0");
    bench.unit.readings.hybrid.result = {
        .decision = {.flow_c = 41.25F,
                     .heat = true,
                     .state = ot3::hybrid::State::Defrost,
                     .degree_minutes = -12.6F,
                     .heating_limited = true,
                     .coasting = true,
                     .condensing_guard = true},
        .curve_c = 40.0F,
        .trim_k = 1.256F,
        .on_fallback = true,
        .window_open = true,
        .reach_assist = true,
    };
    CHECK(state() == "fb-pi+win | defrost | ff=40.0 trim=1.26 tset=41.2 dm=-13 HL coast cond reach");
}

TEST_CASE("/algo-state: active, and what the boiler can do") {
    WebBench bench;
    const auto field = [&bench](const char* name) { return ot3::json::parse(bench.get("/algo-state").text)[name]; };
    CHECK(field("active").number() == 0);
    bench.unit.values.set<Id::HeatingAlgo>(3);
    CHECK(field("active").number() == 1);
    REQUIRE(ot3::settings::set_heating_mode(bench.unit.values, "manual"));
    CHECK(field("active").number() == 0);
    CHECK(field("capMap").text() ==
          "28:P 27:P 15:P 17:P 18:P 33:P 26:P 32:P 116:P 120:P 14:P 56:P 57:P 127:P 125:P 9:P 100:P 7:P ");
    ot3::link::CapabilityMap map(true);
    REQUIRE(map.load({.unsupported = 0b10}, 0));
    bench.unit.readings.hybrid.abilities = &map;
    CHECK(field("capMap").text().starts_with("28:P 27:U 15:P "));
}

/// A message as WebRequests::take_message() handles it.
void take(ot3::settings::Settings& settings, const ot3::network::Readings& readings,
          const ot3::network::WebDeviations& fixes, std::string_view message) {
    if (const auto room_setpoint = ot3::network::take_live_message(settings, readings, fixes, message)) {
        settings.set<Id::RoomSp>(*room_setpoint);
    }
}

TEST_CASE("websocket_received: every message of the original") {
    std::size_t runs = 0;
    for (const Value& run : vectors()["websocket_received"].items()) {
        if (run[1].text() == "message") {
            continue;
        }
        ot3::settings::Settings settings;
        REQUIRE(
            (settings.get<Id::ChMode>() == run[0].text() || ot3::settings::set_heating_mode(settings, run[0].text())));
        if (run[1].text() == "w_mode=water") {
            REQUIRE(ot3::settings::set_hot_water_mode(settings, "off"));  // as during the recording
        }
        const std::uint32_t before = settings.revision();
        CAPTURE(run[1].text());
        take(settings, {}, kOriginalWeb, run[1].text());
        for (const auto& [key, value] : run[2].members()) {
            CHECK(settings.value(id_of(key)) == value_for(id_of(key), value));
        }
        for (const auto& row : ot3::settings::kTable) {
            CAPTURE(row.key);
            CHECK(settings.changed_since(row.id, before) == run[2].has(row.key));
        }
        ++runs;
    }
    CHECK(runs == 27);
}

TEST_CASE("B60: targets by the WebSocket stay in the range that the page gets") {
    ot3::settings::Settings settings;
    ot3::network::Readings readings;
    const auto send = [&settings, &readings](std::string_view message) { take(settings, readings, {}, message); };
    send("c_target=99");
    CHECK(settings.get<Id::RoomSp>() == static_cast<float>(settings.get<Id::RoomSpMax>()));
    send("c_target=-5");
    CHECK(settings.get<Id::RoomSp>() == static_cast<float>(settings.get<Id::RoomSpMin>()));
    send("w_target=99");
    CHECK(settings.get<Id::DhwSp>() == 80.0F);
    send("w_target=0");
    CHECK(settings.get<Id::DhwSp>() == 30.0F);
    send("c_mode=manual");
    readings.boiler.model.max_ch_setpoint_c = 55;
    send("c_target=99");
    CHECK(settings.get<Id::ManualSetpoint>() == 55.0F);
    send("c_target=1");
    CHECK(settings.get<Id::ManualSetpoint>() == 10.0F);
    for (const char* odd : {"", "=", "=5", "c_target", "c_target=nan", "c_target=1e99", "c_mode=", "\0=\0"}) {
        const std::uint32_t before = settings.revision();
        send(odd);
        CHECK(settings.revision() == before);
    }
}

TEST_CASE(
    "B146: the range of the boiler limits the hot-water target; switched off, it is 30 to 80 as in the original") {
    for (const bool is_on : {true, false}) {
        CAPTURE(is_on);
        ot3::Deviations deviations;
        deviations.dhw_setpoint_within_range = is_on;
        ot3::settings::Settings settings;
        ot3::network::Readings readings;
        ot3::link::evaluate_answer(
            {.type = ot3::link::MessageType::ReadAck, .data_id = ot3::link::data_id::kDhwBounds, .data = 0x3728},
            deviations, readings.boiler.model);
        take(settings, readings, {}, "w_target=99");
        CHECK(settings.get<Id::DhwSp>() == (is_on ? 55.0F : 80.0F));
        take(settings, readings, {}, "w_target=1");
        CHECK(settings.get<Id::DhwSp>() == (is_on ? 40.0F : 30.0F));
    }
}

TEST_CASE("websocket_sent: the messages of the original, with the range of the hot water added") {
    for (const Value& run : vectors()["websocket_sent"].items()) {
        CAPTURE(run["case"].text());
        ot3::settings::Settings settings;
        ot3::network::Readings readings;
        readings.boiler.is_lost = false;
        readings.boiler.model.flow_c = {.value = 41.26F, .state = ot3::link::ValueState::Valid};
        readings.boiler.model.dhw_c = {.value = 48.0F, .state = ot3::link::ValueState::Valid};
        readings.boiler.model.ch_upper_c = 80;
        readings.boiler.model.max_ch_setpoint_c = 75;
        readings.room_sensor.temperature_c = 20.46F;
        readings.room_sensor.health = ot3::network::RoomSensorReadings::Health::Good;
        for (const auto& [key, value] : run["settings"].members()) {
            if (key == "maxi") {
                readings.boiler.model.max_ch_setpoint_c = value.integer<std::uint8_t>();
            } else if (key == "upper") {
                readings.boiler.model.ch_upper_c = value.integer<std::uint8_t>();
            } else if (key != "hold") {
                REQUIRE(settings.set(id_of(key), value_for(id_of(key), value)));
            }
        }
        const Value& expected = run["message"];
        if (expected["holdMode"].text() != "off") {  // the core carries out the hold: takes over its result
            const bool boost = expected["holdMode"].text() == "boost";
            readings.hold = {.mode = boost ? HoldMode::Boost : HoldMode::Away,
                             .temperature_c = static_cast<float>(expected["holdSetpoint"].number()),
                             .until_s = expected["holdUntil"].integer<std::int64_t>()};
            settings.set<Id::RoomSp>(readings.hold.temperature_c);
        }
        std::array<char, 1024> buffer{};
        ot3::network::JsonPrinter json(buffer);
        json.open_object();
        ot3::network::write_live_state(json, settings, readings);
        json.close_object();
        REQUIRE(json.result().has_value());
        const Value sent = ot3::json::parse(*json.result());
        CHECK(sent["w_min"].number() == 30);
        CHECK(sent["w_max"].number() == 80);
        CHECK(sent.members().size() == expected.members().size() + 2);
        for (const auto& [name, value] : expected.members()) {
            CAPTURE(name);
            CHECK(to_json(sent[name]) == to_json(value));
        }
    }
}

}  // namespace
