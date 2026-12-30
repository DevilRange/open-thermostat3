#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <limits>
#include <string>
#include <vector>

#include "json_printer.h"
#include "ot3/update/state_text.h"
#include "vectors.h"
#include "web_bench.h"

namespace {

using namespace ot3::test;
using ot3::json::Value;
using ot3::settings::Id;

const Value& vectors() {
    static const Value kVectors = load_vectors("03-http.json");
    return kVectors;
}

std::string type_name(const Value& value) {
    switch (value.type()) {
        case Value::Type::Null:
            return "null";
        case Value::Type::Bool:
            return "bool";
        case Value::Type::Number:
            return "number";
        case Value::Type::String:
            return "string";
        case Value::Type::Array:
            return "list";
        case Value::Type::Object:
            break;
    }
    return "object";
}

/// Fields of ours that 3.0.0 does not send (spec 03c, 4.3 and 3c-9; docs/features, F02, F05, F06, F07 and F10).
bool is_ours(std::string_view path, std::string_view name) {
    constexpr auto kAdded = std::to_array<std::string_view>(
        {"boostDelta", "boostMinutes", "openWindowEn", "pidFloor", "pidFloorInUse", "sensorFallback", "nextPointTime",
         "nextPointSetpoint", "exhaustOther", "burnerProt", "bpRest", "bpLimit"});
    if (std::ranges::find(kAdded, name) != kAdded.end()) {
        return true;
    }
    const bool is_system = path.starts_with("/system");
    if (name.starts_with("curveOutside")) {
        return is_system || path == "/config-thermostat-state";
    }
    return is_system && (name == "chTarget" || name == "chTemp" || name == "outsideTemp");
}

TEST_CASE("json_types: all fields of the original in its order") {
    std::size_t answers = 0;
    for (const auto& [path, fields] : vectors()["json_types"].members()) {
        if (ot3::network::find_route(Method::Get, path) == nullptr) {
            continue;
        }
        CAPTURE(path);
        WebBench bench;
        bench.unit.readings.outside.selected_c = 4.2F;
        bench.unit.readings.room_sensor.temperature_c = 20.5F;
        const Answer answer = bench.get(path);
        CHECK(answer.status == 200);
        CHECK(answer.type == ot3::network::ContentType::Json);
        const Value sent = ot3::json::parse(answer.text);
        auto expected = fields.members().begin();
        for (const auto& [name, value] : sent.members()) {
            CAPTURE(name);
            if (is_ours(path, name) && (expected == fields.members().end() || expected->first != name)) {
                continue;
            }
            REQUIRE(expected != fields.members().end());
            CHECK(name == expected->first);
            CHECK(type_name(value) == expected->second.text());
            ++expected;
        }
        CHECK(expected == fields.members().end());
        ++answers;
    }
    CHECK(answers == 8);
}

TEST_CASE("requests: the answers of the reading addresses, character by character") {
    std::size_t runs = 0;
    for (const Value& run : vectors()["requests"].items()) {
        const std::string& path = run["url"].text();
        if (run["method"].text() != "GET" || ot3::network::find_route(Method::Get, path) == nullptr) {
            continue;
        }
        WebBench bench;
        bench.unit.readings.mqtt.room_topic =
            "diyless_thermostat_A1B2C3D4E5F6/cmnd/things/thermostat/properties/temperature";
        CHECK(bench.get(path).text == run["text"].text());
        ++runs;
    }
    CHECK(runs == 4);
}

TEST_CASE("/config-state shows what is stored") {
    WebBench bench;
    auto& values = bench.unit.values;
    values.set<Id::ChMin>(37.0F);
    values.set<Id::PidKi>(0.008F);
    values.set<Id::IntSensOffs>(236);
    values.set<Id::ExtSensOffs>(126);
    REQUIRE(values.set(Id::MqttPass, std::string_view("hidden")));
    REQUIRE(values.set(Id::MqttUser, std::string_view("a\"b\\c\n")));
    bench.unit.readings.integral = 39.6F;
    const std::string text(bench.get("/config-state").text);
    CHECK(text.find("hidden") == std::string::npos);
    for (const char* line : {"\"chMin\": 37,", "\"pidKi\": 0.008,", "\"intSensorOffset\": -1,",
                             "\"extSensorOffset\": 6.3,", "\"mqttHasPassword\": true,", "\"pidIntegral\": 39.6,",
                             R"("mqttUser": "a\"b\\c\u000a",)", "\"webAuthHasPass\": false\r\n}"}) {
        CAPTURE(line);
        CHECK(text.find(line) != std::string::npos);
    }
}

TEST_CASE("a text that does not fit its buffer is no text at all") {
    for (const std::size_t size : {std::size_t{0}, std::size_t{1}, std::size_t{100}, std::size_t{1000}}) {
        CAPTURE(size);
        std::vector<char> buffer(size);
        ot3::network::JsonPrinter json(buffer);
        json.open_object();
        for (int member = 0; member < 100; ++member) {
            json.whole("member", member);
        }
        json.close_object();
        CHECK_FALSE(json.result().has_value());
    }
}

TEST_CASE("an answer that does not fit is refused as a whole") {
    constexpr std::size_t kLeast = ot3::update::kStateTextBytes;  // less than this no program may hand over
    for (const std::size_t size : {kLeast, kLeast + 1}) {
        WebBench bench({}, size);
        const Answer answer = bench.get("/config-state");
        CHECK(answer.status == 500);
        CHECK(answer.text == "The answer is too long");
    }
}

/// One field of an answer.
Value field(WebBench& bench, std::string_view path, const std::string& name) {
    return ot3::json::parse(bench.get(path).text)[name];
}

TEST_CASE("/system-status: memory in KiB, rounded down, and the share that is in pieces") {
    WebBench bench;
    bench.unit.readings.memory = {.free_bytes = 114'700, .largest_block_bytes = 69'700, .lowest_free_bytes = 76'799};
    CHECK(field(bench, "/system-status", "memFreeTotal").number() == 112);
    CHECK(field(bench, "/system-status", "memFreeLargest").number() == 68);
    CHECK(field(bench, "/system-status", "memFreeSmallest").number() == 74);
    CHECK(field(bench, "/system-status", "memFrag").text() == "40%");
}

TEST_CASE("/system-status: the first error that applies") {
    using Health = ot3::network::RoomSensorReadings::Health;
    WebBench bench;
    auto& readings = bench.unit.readings;
    const auto error = [&bench] { return field(bench, "/system-status", "uiError").text(); };
    readings.mqtt.in_use = true;
    readings.boiler.model.fault = true;
    readings.boiler.model.diagnostic = true;
    readings.boiler.model.oem_fault = 133;
    readings.boiler.is_lost = true;
    CHECK(error() == "OT conn loss");
    CHECK(field(bench, "/system-status", "otStatus").text() == "No connection");
    readings.boiler.is_lost = false;  // one answer is late
    CHECK(error() == "Boiler error 133");
    CHECK(field(bench, "/system-status", "otStatus").text() == "No connection");
    readings.boiler.connection = ot3::link::Connection::Fault;
    CHECK(field(bench, "/system-status", "otStatus").text() == "Fault");
    readings.boiler.model.fault_flags = 0x04;
    CHECK(error() == "Boiler error 133 (low water pressure)");
    readings.boiler.model.fault_flags = 0xFF;
    CHECK(error() ==
          "Boiler error 133 (service required, low water pressure, gas/flame fault, air pressure fault, water "
          "over-temp)");
    CHECK(field(bench, "/system-status", "faultFlags").text() ==
          "service required, low water pressure, gas/flame fault, air pressure fault, water over-temp");
    readings.boiler.model.fault = false;
    CHECK(error() == "Boiler service");
    readings.boiler.connection = ot3::link::Connection::Ok;
    CHECK(field(bench, "/system-status", "otStatus").text() == "OK");
    readings.boiler.model.diagnostic = false;
    CHECK(error() == "Sensor error");
    CHECK(field(bench, "/system-status", "sensorState").text() == "Waiting...");
    readings.room_sensor.health = Health::Failed;
    CHECK(error() == "Sensor error");
    readings.room_sensor.fallback.active = true;  // the built-in sensor stands in, so the room is known (F01)
    CHECK(error() == "MQTT error: Disconnected");
    readings.room_sensor.fallback.active = false;
    readings.room_sensor.health = Health::Warning;
    CHECK(field(bench, "/system-status", "sensorState").text() == "WARNING");
    CHECK(error() == "MQTT error: Disconnected");
    readings.mqtt.error = "Connection refused";
    CHECK(error() == "MQTT error: Connection refused");
    readings.mqtt.connected = true;
    CHECK(error().empty());
}

TEST_CASE("/system-status: the exhaust temperature in the other number format, with the switch and without (F02)") {
    using ot3::link::ExhaustFormat;
    WebBench bench;
    ot3::network::BoilerReadings& boiler = bench.unit.readings.boiler;
    const auto exhaust = [&bench] { return field(bench, "/system-status", "exhaustTemperature"); };
    boiler.model.exhaust_c = 0x2D00;  // 45 degrees with 8 bits behind the point
    boiler.model.exhaust_is_known = true;
    CHECK(exhaust().number() == 0x2D00);  // the switch is off: as the original
    boiler.is_lost = true;
    CHECK(exhaust().number() == 0x2D00);
    boiler.is_lost = false;
    boiler.model.exhaust_format = ExhaustFormat::Unknown;
    CHECK(exhaust().is_null());
    boiler.model.exhaust_format = ExhaustFormat::Fraction;
    CHECK(exhaust().number() == 45);
    boiler.is_lost = true;
    CHECK(exhaust().is_null());

    CHECK(field(bench, "/config-state", "exhaustOther").number() == 0);
    bench.unit.values.set<Id::ExhaustOther>(true);
    CHECK(field(bench, "/config-state", "exhaustOther").number() == 1);
}

TEST_CASE("/system-status: values that are not known") {
    WebBench bench;
    auto& readings = bench.unit.readings;
    CHECK(field(bench, "/system-status", "time").text() == "--:--:--");
    CHECK(field(bench, "/system-status", "bleSensorBatt").text() == "--");
    CHECK(field(bench, "/system-status", "outsideTemp").is_null());
    CHECK(field(bench, "/system-status", "chWaterPressure").number() == 0);  // not asked yet, as the original
    CHECK_FALSE(ot3::json::parse(bench.get("/system-status").text).has("wifiRssi"));
    readings.boiler.model.pressure_bar.state = ot3::link::ValueState::NoValue;
    CHECK(field(bench, "/system-status", "chWaterPressure").is_null());
    readings.wifi.connected = true;
    readings.wifi.signal_dbm = -58;
    readings.bluetooth.battery_mv = 2820;
    readings.bluetooth.battery_percent = 77;
    CHECK(field(bench, "/system-data", "wifiRssi").number() == -58);
    CHECK(field(bench, "/system-status", "bleSensorBatt").text() == "2820mV; 77%");
}

TEST_CASE("F12: a thermometer tells only the voltage or only the percent, and one that repeats itself is named") {
    WebBench bench;
    auto& sensor = bench.unit.readings.bluetooth;
    sensor.battery_percent = 0;  // empty, but it still sends
    CHECK(field(bench, "/system-status", "bleSensorBatt").text() == "0%");
    sensor.battery_percent.reset();
    sensor.battery_mv = 2820;
    CHECK(field(bench, "/system-status", "bleSensorBatt").text() == "2820mV");
    CHECK_FALSE(ot3::json::parse(bench.get("/system-status").text).has("thermometerRepeats"));
    sensor.repeats_itself = true;
    CHECK(field(bench, "/system-status", "thermometerRepeats").number() == 1);  // true
}

TEST_CASE("F04: the value of the built-in sensor beside another source, and nothing without one") {
    WebBench bench;
    for (const char* answer : {"/system-status", "/system-data"}) {
        CAPTURE(answer);
        bench.unit.readings.room_sensor.builtin_c.reset();
        CHECK_FALSE(ot3::json::parse(bench.get(answer).text).has("SensorInt"));
        bench.unit.readings.room_sensor.builtin_c = 23.5F;
        CHECK(field(bench, answer, "SensorInt").number() == 23.5);
    }
}

TEST_CASE("B95: the time with its date, as it comes from the application") {
    WebBench bench;
    bench.unit.readings.local_time = "2026-01-14 18:20:05";
    CHECK(field(bench, "/system-status", "time").text() == "2026-01-14 18:20:05");
}

TEST_CASE("the reason of a restart is told only after a crash") {
    WebBench bench;
    CHECK(bench.get("/system-status").text.find("restartReason") == std::string_view::npos);
    bench.unit.readings.restart_reason = "Crash: assert failed: multi_heap_free (head != NULL)";
    CHECK(field(bench, "/system-status", "restartReason").text() ==
          "Crash: assert failed: multi_heap_free (head != NULL)");
}

TEST_CASE("the page learns of a reduced start, and all other answers stay as they are (decision 68)") {
    WebBench bench;
    CHECK(bench.get("/system-status").text.find("reduced") == std::string_view::npos);
    bench.unit.readings.reduced_start = {.active = true, .minutes_left = 42};
    CHECK(bench.get("/system-status").text.find(R"("reducedStart": true)") != std::string_view::npos);
    CHECK(field(bench, "/system-status", "reducedMin").number() == 42);
}

TEST_CASE("B144: nvsStatus says when nothing can be stored") {
    WebBench bench;
    CHECK(field(bench, "/system-status", "nvsStatus").text() == "OK");
    bench.unit.flash = ot3::network::Storage::Closed;
    CHECK(field(bench, "/system-status", "nvsStatus").text() == "FAILED");
    bench.unit.flash = ot3::network::Storage::NoFlash;
    CHECK(field(bench, "/system-data", "nvsStatus").text() == "FAILED");
}

TEST_CASE("a Wi-Fi network that could not be stored is named, otherwise there is no such field") {
    WebBench bench;
    CHECK_FALSE(ot3::json::parse(bench.get("/system-status").text).has("notSaved"));
    bench.unit.readings.wifi.is_kept = false;
    const Value names = field(bench, "/system-status", "notSaved");
    REQUIRE(names.size() == 1);
    CHECK(names[0].text() == "wifi");
}

TEST_CASE("the outside temperature of the boiler carries the offset of the user") {
    WebBench bench;
    bench.unit.readings.boiler.model.outside_c = {.value = 4.5F, .state = ot3::link::ValueState::Valid};
    bench.unit.values.set<Id::ExtSensOffs>(236);
    CHECK(field(bench, "/system-status", "outsideTemperature").number() == 3.5);
    CHECK(field(bench, "/config-thermostat-state", "outsideOtTemp").number() == 3.5);
}

TEST_CASE("the outside temperature the heating curve works with (3c-9), for the page of the source and for Home") {
    using Origin = ot3::control::CurveOutside::Origin;
    for (const char* path : {"/config-thermostat-state", "/system-status"}) {
        CAPTURE(path);
        WebBench bench;
        const auto state = [&bench, path] { return std::string(field(bench, path, "curveOutsideState").text()); };
        const auto value = [&bench, path] { return field(bench, path, "curveOutsideTemp"); };
        CHECK(value().is_null());
        CHECK(state() == "none");
        bench.unit.readings.outside.curve = {.value_c = 0.0F, .origin = Origin::Assumed};
        CHECK(value().number() == 0);
        CHECK(state() == "assumed");
        CHECK(field(bench, path, "outsideTemp").is_null());  // still unknown
        bench.unit.readings.outside.curve = {.value_c = 4.0F, .origin = Origin::Last};
        CHECK(state() == "last");
        bench.unit.readings.outside.curve = {.value_c = 4.0F, .origin = Origin::Live};
        CHECK(state() == "live");
    }
}

TEST_CASE("the next point of the schedule: always both fields, null as long as no point will act") {
    WebBench bench;
    CHECK(field(bench, "/system-status", "nextPointTime").is_null());
    CHECK(field(bench, "/system-status", "nextPointSetpoint").is_null());
    bench.unit.readings.next_point = {.time = "2027-01-04 06:30:00", .setpoint_c = 21.5F};
    CHECK(field(bench, "/system-status", "nextPointTime").text() == "2027-01-04 06:30:00");
    CHECK(field(bench, "/system-status", "nextPointSetpoint").number() == 21.5);
}

TEST_CASE("the floor of the PID in use: null before the control has run, 0 without one") {
    WebBench bench;
    CHECK(field(bench, "/config-thermostat-state", "pidFloorInUse").is_null());
    for (const float floor_c : {0.0F, 40.0F}) {
        bench.unit.readings.pid_floor_c = floor_c;
        CHECK(field(bench, "/config-thermostat-state", "pidFloorInUse").number() == floor_c);
    }
}

TEST_CASE("F01: how long the built-in sensor has stood in for the chosen one, only while it does") {
    WebBench bench;
    ot3::network::RoomSensorReadings& sensor = bench.unit.readings.room_sensor;
    sensor.health = ot3::network::RoomSensorReadings::Health::Failed;
    const auto status = [&bench] { return ot3::json::parse(bench.get("/system-status").text); };
    CHECK_FALSE(status().has("roomFallbackMin"));
    sensor.fallback = {.active = true, .minutes = 0};
    CHECK(status()["roomFallbackMin"].number() == 0);
    sensor.fallback.minutes = 75;
    CHECK(status()["roomFallbackMin"].number() == 75);
    CHECK(status()["sensorState"].text() == "FAILED");  // of the chosen sensor
}

TEST_CASE("the name of the room sensor, also for a number that is none") {
    WebBench bench;
    for (const auto& [source, name] : {std::pair{0, "BuiltIn"},
                                       {1, "MQTT"},
                                       {2, "Bluetooth"},
                                       {3, "External"},
                                       {4, "BuiltIn"},
                                       {-1, "BuiltIn"},
                                       {std::numeric_limits<int>::min(), "BuiltIn"}}) {
        bench.unit.values.set<Id::TempSource>(source);
        CHECK(field(bench, "/sensor-config-state", "sensorMode").text() == name);
    }
}

}  // namespace
