#include "ot3/mqtt_state.h"

#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "json.h"
#include "mqtt_fixes.h"

namespace {

using namespace ot3::mqtt;
using ot3::json::Value;
using ot3::link::BoilerValue;
using ot3::link::ValueState;
using ot3::settings::Id;
using ot3::test::kMqttOriginal;
using ot3::test::only;

struct Bench {
    Value state(bool first = false) {
        const auto text = write_state(id, settings, live, first, fixes, buffer);
        REQUIRE(text.has_value());
        return ot3::json::parse(std::string(*text));
    }
    Value schedule() {
        const auto text = write_schedule(settings, buffer);
        REQUIRE(text.has_value());
        return ot3::json::parse(std::string(*text));
    }
    void set_mode(std::string_view mode) { REQUIRE(settings.set(Id::ChMode, mode)); }

    DeviceId id{MacAddress{1, 2, 3, 4, 5, 6}};
    ot3::settings::Settings settings;
    LiveValues live;
    MqttDeviations fixes = kMqttOriginal;
    std::array<char, 4096> buffer{};
};

TEST_CASE("the room temperature is that of the sensor, the raw one is the filtered value") {
    Bench bench;
    bench.live.room = {.raw_c = 20.25F, .valid = true, .ready = true, .failed = false};
    bench.live.room_filtered_c = 20.5F;
    CHECK(bench.state()["temperature"].number() == 20.25);
    CHECK(bench.state()["temperatureRaw"].number() == 20.5);
    for (const float missing : {0.0F, kNoTemperature}) {
        bench.live.room_filtered_c = missing;
        CHECK_FALSE(bench.state().has("temperatureRaw"));
        CHECK(bench.state()["temperature"].number() == 20.25);
    }
}

TEST_CASE("the room temperature is only told while the sensor is good") {
    Bench bench;
    bench.live.room_filtered_c = 20.5F;
    bench.live.room = {.raw_c = 20.25F, .valid = true, .ready = true, .failed = true};
    CHECK(bench.state()["temperature"].is_null());
    CHECK(bench.state().has("temperatureRaw"));
    CHECK(bench.state()["temperatureRaw"].is_null());
    CHECK(bench.state()["SensorError"].number() == 1);
    bench.live.room = {.raw_c = 20.25F, .valid = true, .ready = false, .failed = false};
    CHECK(bench.state()["temperature"].is_null());
    CHECK(bench.state()["SensorReady"].number() == 0);
}

TEST_CASE("Home Assistant sees the mode in two entities of which one is off") {
    Bench bench;
    struct Row {
        std::string_view mode;
        std::string automatic;
        std::string manual;
        bool enabled;
    };
    for (const Row& row : {Row{"off", "off", "off", false}, Row{"heat", "heat", "off", true},
                           Row{"cool", "cool", "off", false}, Row{"manual", "off", "heat", false}}) {
        INFO(row.mode);
        bench.set_mode(row.mode);
        const Value state = bench.state();
        CHECK(state["mode"].text() == row.automatic);
        CHECK(state["mode_manual"].text() == row.manual);
        CHECK(state["CHEnabled"].number() == (row.enabled ? 1 : 0));
    }
}

TEST_CASE("the actions of heating and hot water follow the boiler") {
    Bench bench;
    bench.set_mode("heat");
    bench.live.boiler.ch_active = true;
    bench.live.boiler.flame = true;
    CHECK(bench.state()["action"].text() == "heating");
    CHECK(bench.state()["action_manual"].text() == "heating");
    CHECK(bench.state()["DHWAction"].text() == "idle");
    bench.live.boiler.dhw_active = true;
    CHECK(bench.state()["DHWAction"].text() == "heating");
    bench.set_mode("cool");
    CHECK(bench.state()["action"].text() == "idle");
    bench.live.cooling_requested = true;
    CHECK(bench.state()["action"].text() == "cooling");
    CHECK(bench.state()["action_manual"].text() == "cooling");
    REQUIRE(bench.settings.set(Id::DhwMode, std::string_view("off")));
    const Value state = bench.state();
    CHECK(state["DHWAction"].text() == "off");
    CHECK(state["DHWMode"].text() == "off");
    CHECK(state["DHWEnabled"].number() == 0);
}

TEST_CASE("each flag of the boiler has its own member") {
    struct Row {
        const char* name;
        bool ot3::link::BoilerModel::* flag;
    };
    using Boiler = ot3::link::BoilerModel;
    const std::array rows = {Row{"CHState", &Boiler::ch_active}, Row{"DHWState", &Boiler::dhw_active},
                             Row{"FlameState", &Boiler::flame}, Row{"FaultState", &Boiler::fault},
                             Row{"DiagnosticState", &Boiler::diagnostic}};
    for (const Row& set : rows) {
        Bench bench;
        bench.live.boiler.*set.flag = true;
        const Value state = bench.state();
        for (const Row& row : rows) {
            INFO(set.name, " ", row.name);
            CHECK((state[row.name].number() == 1) == (row.flag == set.flag));
        }
    }
}

TEST_CASE("a value that the boiler does not have is null") {
    Bench bench;
    bench.live.boiler.flow_c = {.value = 41.26F, .state = ValueState::Valid};
    bench.live.boiler.return_c = {.value = 35.5F, .state = ValueState::NoValue};
    const Value state = bench.state();
    CHECK(state["CHTemperature"].number() == doctest::Approx(41.26));
    CHECK(state["temperature_manual"].text() == "41.3");
    CHECK(state["CHRetTemp"].is_null());
    bench.live.boiler.flow_c.state = ValueState::NoValue;
    CHECK(bench.state()["temperature_manual"].is_null());
}

TEST_CASE("without the boiler all its values are empty texts, the others stay") {
    Bench bench;
    bench.live.boiler_lost = true;
    bench.live.boiler.fault_flags = 1;
    const Value state = bench.state();
    for (const char* name : {"DHWAction", "CHState", "CHTemperature", "CHPressure", "CHRetTemp", "DHWState",
                             "temperature_manual", "DHWTemperature", "DHW2Temperature", "OtOutsideTemp", "ExhaustTemp",
                             "FlameState", "FlameLevel", "FaultState", "FaultCode", "FaultFlags", "DiagnosticState"}) {
        INFO(name);
        CHECK(state[name].text().empty());
    }
    CHECK(state["CHSetpoint"].number() == 0);
    CHECK(state["OTConnLoss"].number() == 1);
    CHECK(state["OTConnState"].number() == 0);
}

TEST_CASE("without the boiler nobody knows the action, except that it is off in the mode off") {
    Bench bench;
    bench.live.boiler_lost = true;
    CHECK(bench.state()["action"].text() == "off");
    CHECK(bench.state()["action_manual"].text() == "off");
    bench.set_mode("heat");
    CHECK(bench.state()["action"].text().empty());
    CHECK(bench.state()["action_manual"].text().empty());
}

TEST_CASE("the faults of the boiler are told") {
    Bench bench;
    bench.live.boiler.fault = true;
    bench.live.boiler.oem_fault = 17;
    bench.live.boiler.diagnostic = true;
    bench.live.boiler.fault_flags = 5;
    const Value state = bench.state();
    CHECK(state["FaultState"].number() == 1);
    CHECK(state["FaultCode"].number() == 17);
    CHECK(state["DiagnosticState"].number() == 1);
    CHECK(state["FaultFlags"].text() == "service required, low water pressure");
}

TEST_CASE("the outside temperature of the boiler has the offset of the user") {
    Bench bench;
    bench.live.boiler.outside_c = {.value = 3.5F, .state = ValueState::Valid};
    bench.settings.set<Id::ExtSensOffs>(20);  // steps of 0.05
    CHECK(bench.state()["OtOutsideTemp"].number() == 4.5);
    bench.settings.set<Id::ExtSensOffs>(256 - 20);  // below zero
    CHECK(bench.state()["OtOutsideTemp"].number() == 2.5);
}

TEST_CASE("the integral is an empty text while the retained value is awaited") {
    Bench bench;
    CHECK(bench.state()["IntegralTerm"].text().empty());
    CHECK(bench.state()["IntegralTermRestored"].number() == 0);
    bench.live.integral = 40.5F;
    CHECK(bench.state()["IntegralTermRestored"].number() == 0);
    bench.live.integral_restored = true;
    CHECK(bench.state()["IntegralTerm"].number() == 40.5);
    CHECK(bench.state()["IntegralTermRestored"].number() == 1);
}

TEST_CASE("some members are only there when they have something to say") {
    Bench bench;
    for (const char* name : {"BoardReset", "SensorExt", "SensorInt", "WiFiRssi"}) {
        CHECK_FALSE(bench.state().has(name));
    }
    CHECK(bench.state(true)["BoardReset"].number() == 1);
    bench.live.wired_c = 19.5F;
    bench.live.builtin_c = 20.5F;
    bench.live.wifi_rssi_dbm = -61;
    CHECK(bench.state()["SensorExt"].number() == 19.5);
    CHECK(bench.state()["SensorInt"].number() == 20.5);
    CHECK(bench.state()["WiFiRssi"].number() == -61);
}

TEST_CASE("the Bluetooth sensor tells what it sends and null for the rest") {
    Bench bench;
    bench.live.bluetooth = BluetoothReport{.connected = true,
                                           .battery_mv = 2950,
                                           .battery_percent = std::nullopt,
                                           .humidity_percent = 47,
                                           .temperature_c = 20.5F,
                                           .packet_loss_percent = 12,
                                           .rssi_dbm = -80,
                                           .last_seen_s = 3};
    const Value state = bench.state();
    CHECK(state["bleBatt"].number() == 2950);
    CHECK(state["bleBattLevel"].is_null());
    CHECK(state["bleHumidity"].number() == 47);
    CHECK(state["bleTemp"].number() == 20.5);
    CHECK(state["blePacketLossRatio"].number() == 12);
    CHECK(state["bleRssi"].number() == -80);
    CHECK(state["bleLastSeen"].number() == 3);
    bench.live.bluetooth->connected = false;  // the old values are not told
    const Value lost = bench.state();
    for (const char* name :
         {"bleBatt", "bleBattLevel", "bleHumidity", "bleTemp", "blePacketLossRatio", "bleRssi", "bleLastSeen"}) {
        INFO(name);
        CHECK(lost[name].is_null());
    }
}

TEST_CASE("the values of a source are only told while it is selected and has a current one") {
    Bench bench;
    const std::array<SourceReport*, 7> sources = {
        &bench.live.pushed_room, &bench.live.builtin,          &bench.live.wired,      &bench.live.pushed_outside,
        &bench.live.diyless,     &bench.live.open_weather_map, &bench.live.weather_api};
    const std::array<std::string, 7> names = {
        "mqttSen", "intSen", "stmExtSen", "mqttOutSen", "diylessOutSen", "openWeatherMapOutSen", "weatherApiOutSen"};
    for (std::size_t i = 0; i < sources.size(); ++i) {
        INFO(names[i]);
        *sources[i] = {.selected = false, .connected = true, .temperature_c = 7.5F, .last_seen_s = 9};
        const Value unused = bench.state();
        CHECK(unused[names[i] + "State"].number() == 0);
        CHECK(unused[names[i] + "ConnState"].is_null());
        CHECK(unused[names[i] + "Temp"].is_null());
        sources[i]->selected = true;
        const Value used = bench.state();
        CHECK(used[names[i] + "State"].number() == 1);
        CHECK(used[names[i] + "ConnState"].number() == 1);
        CHECK(used[names[i] + "Temp"].number() == 7.5);
        CHECK(used.has(names[i] + "LastSeen") == (names[i] != "intSen"));
        if (names[i] != "intSen") {
            CHECK(unused[names[i] + "LastSeen"].is_null());
            CHECK(used[names[i] + "LastSeen"].number() == 9);
        }
        sources[i]->connected = false;
        const Value lost = bench.state();
        CHECK(lost[names[i] + "State"].number() == 1);
        CHECK(lost[names[i] + "ConnState"].is_null());  // never false
        CHECK(lost[names[i] + "Temp"].is_null());
        CHECK((names[i] == "intSen" || lost[names[i] + "LastSeen"].is_null()));
        sources[i]->selected = false;
    }
}

TEST_CASE("settings and display appear with their values") {
    Bench bench;
    bench.settings.set<Id::ChMin>(37.0F);
    bench.settings.set<Id::ChLimit>(56.0F);
    bench.settings.set<Id::DispActBright>(std::uint8_t{200});
    bench.settings.set<Id::DispDimBright>(std::uint8_t{20});
    bench.settings.set<Id::ScheduleEn>(true);
    bench.live.display = {.level = 20, .lit = true, .dimmed = true, .ambient_light = 1234};
    bench.live.boiler.ch_upper_c = 82;
    bench.live.boiler.max_ch_setpoint_c = 71;
    CHECK(bench.state()["chBoilerUpper"].is_null());  // start values, not told by the boiler
    CHECK(bench.state()["chBoilerMax"].is_null());
    bench.live.boiler.ch_upper_is_known = true;
    bench.live.boiler.max_ch_setpoint_is_known = true;
    const Value state = bench.state();
    CHECK(state["chMin"].number() == 37);
    CHECK(state["chMax"].number() == 56);
    CHECK(state["chBoilerUpper"].number() == 82);
    CHECK(state["chBoilerMax"].number() == 71);
    CHECK(state["dispOnLvl"].number() == 200);
    CHECK(state["dispDimLvl"].number() == 20);
    CHECK(state["dispCurrLvl"].number() == 20);
    CHECK(state["dispLit"].number() == 1);
    CHECK(state["dispDim"].number() == 1);
    CHECK(state["ambLight"].number() == 1234);
    CHECK(state["scheduleEnabled"].number() == 1);
    bench.live.boiler.ch_upper_c = 200;
    bench.live.boiler.max_ch_setpoint_c = 128;
    CHECK(bench.state()["chBoilerUpper"].number() == -56);  // signed, as in the original
    CHECK(bench.state()["chBoilerMax"].number() == -128);
}

TEST_CASE("a state message that does not fit is reported and nothing is written behind the buffer") {
    Bench bench;
    const std::size_t needed =
        write_state(bench.id, bench.settings, bench.live, true, bench.fixes, bench.buffer)->size();
    bench.buffer[needed] = '#';
    const std::span<char> exact = std::span(bench.buffer).first(needed);
    CHECK(write_state(bench.id, bench.settings, bench.live, true, bench.fixes, exact).has_value());
    CHECK_FALSE(
        write_state(bench.id, bench.settings, bench.live, true, bench.fixes, exact.first(needed - 1)).has_value());
    CHECK(bench.buffer[needed] == '#');
}

TEST_CASE("the schedule message contains the stored schedule as it is") {
    Bench bench;
    bench.settings.set<Id::ScheduleEn>(true);
    REQUIRE(bench.settings.set(Id::Schedule, std::string_view(R"({"mo":[{"t":"07:00","v":18.5}]})")));
    const Value message = bench.schedule();
    CHECK(message["skd_en"].number() == 1);
    CHECK(message["skd"]["mo"][0]["v"].number() == 18.5);
}

TEST_CASE("a stored schedule that is no JSON object or list does not break the message") {
    Bench bench;
    for (const char* text : {"", "nonsense", R"("a")", R"({"mo":)"}) {
        INFO(text);
        REQUIRE(bench.settings.set(Id::Schedule, std::string_view(text)));
        CHECK(bench.schedule()["skd"].members().empty());
    }
}

TEST_CASE("B55: without the boiler its values are null") {
    Bench bench;
    bench.fixes = only(&MqttDeviations::lost_values_are_null);
    bench.set_mode("heat");
    bench.live.boiler.flow_c = {.value = 41.26F, .state = ValueState::Valid};
    CHECK(bench.state()["CHTemperature"].number() == doctest::Approx(41.26));
    bench.live.boiler_lost = true;
    const Value state = bench.state();
    for (const char* name :
         {"action", "action_manual", "DHWAction", "CHState", "CHTemperature", "CHPressure", "CHRetTemp", "DHWState",
          "temperature_manual", "DHWTemperature", "DHW2Temperature", "OtOutsideTemp", "ExhaustTemp", "FlameState",
          "FlameLevel", "FaultState", "FaultCode", "FaultFlags", "DiagnosticState"}) {
        INFO(name);
        CHECK(state[name].is_null());
    }
    CHECK(state["IntegralTerm"].text().empty());  // the retained value is awaited, whatever the boiler does
    bench.set_mode("off");
    CHECK(bench.state()["action"].text() == "off");
}

}  // namespace
