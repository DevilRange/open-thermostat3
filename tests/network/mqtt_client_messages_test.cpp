// What the client copies from the application and hands to the broker.
#include <doctest/doctest.h>

#include <string>
#include <utility>

#include "mqtt_client_bench.h"

namespace {

using ot3::settings::Id;
using ot3::test::Calls;
using ot3::test::has;
using Bench = ot3::test::ClientBench;

constexpr const char* kState = "/thermostat/properties";

TEST_CASE("once the broker has said yes, the client subscribes and sends everything with the next pass") {
    Bench bench;
    bench.pass_until_call();
    CHECK_FALSE(bench.client.status().connected);
    bench.house.live.uptime_s = 77;
    bench.connection.go_up();
    CHECK(bench.client.status().connected);
    bench.pass();
    const std::string base = "diyless_thermostat_010203040506";
    CHECK(bench.connection.filters == Calls{base + "/cmnd/#", base + "/iterm"});
    CHECK(bench.connection.sent.empty());
    bench.pass();
    CHECK(bench.count("homeassistant/") > 70);
    CHECK(bench.count("/avail") >= 1);
    CHECK(has(bench.sent(kState).payload, "\"uptime\":77"));
    CHECK(has(bench.sent(kState).payload, "-61"));  // the signal comes from the network, not from the application
}

TEST_CASE("the state goes out every 5 s, with the values of that time") {
    Bench bench;
    bench.connect();
    bench.pass();
    bench.connection.sent.clear();
    bench.house.live.uptime_s = 78;
    bench.pass_for(4750);
    CHECK(bench.count(kState) == 0);
    bench.pass();
    CHECK(bench.count(kState) == 1);
    CHECK(has(bench.sent(kState).payload, "\"uptime\":78"));
}

TEST_CASE("F04: the entity of the built-in sensor reads its value in the state, no extra message") {
    constexpr const char* kBuiltin = "/intSenTemp/config";
    constexpr const char* kOldBuiltin = "/builtinSensorTemp/config";
    Bench bench;
    bench.house.live.builtin_c = 23.5F;
    bench.connect();
    bench.pass();
    CHECK(bench.count(kBuiltin) == 1);
    CHECK(has(bench.sent(kBuiltin).payload, "value_json.SensorInt"));
    CHECK(bench.count(kOldBuiltin) == 1);
    CHECK(bench.sent(kOldBuiltin).payload.empty());
    CHECK(has(bench.sent(kState).payload, "\"SensorInt\":23.5"));
    bench.connection.sent.clear();
    bench.house.live.builtin_c = 24.0F;
    bench.pass_for(4750);
    CHECK(bench.count("/thermostat/") == 0);
    bench.pass();
    CHECK(bench.count(kState) == 1);
    CHECK(has(bench.sent(kState).payload, "\"SensorInt\":24"));
    CHECK(bench.count(kBuiltin) + bench.count(kOldBuiltin) == 0);
}

TEST_CASE("while the main loop has no time, nothing is sent and the connection stays") {
    Bench bench;
    bench.connect();
    bench.pass_for(1000);
    bench.connection.sent.clear();
    bench.house.is_busy = true;
    bench.pass_for(20'000);
    CHECK(bench.connection.sent.empty());
    CHECK(bench.connection.calls.empty());
    bench.house.is_busy = false;
    bench.pass();
    CHECK(bench.count(kState) == 1);
}

TEST_CASE("the log goes out once, and no word between copying and sending is lost") {
    Bench bench;
    bench.house.values.set<Id::OtMqttOut>(1);
    bench.connect();
    bench.house.log = {{.time_ms = 1, .word = 0x80190001}, {.time_ms = 2, .word = 0x80190002}};
    bench.pass();
    CHECK(has(bench.sent("/otlog").payload, "0002"));
    bench.house.log.push_back({.time_ms = 3, .word = 0x80190003});
    bench.connection.sent.clear();
    bench.pass();
    CHECK(bench.house.log.size() == 1);
    CHECK(bench.count("/otlog") == 0);
    bench.pass_for(5000);
    CHECK(bench.count("/otlog") == 1);
    CHECK(has(bench.sent("/otlog").payload, "0003"));
    CHECK_FALSE(has(bench.sent("/otlog").payload, "0002"));
}

TEST_CASE("the integral is asked for only while it can be sent, and is retained") {
    Bench bench;
    bench.house.integral = "12.3456;1700000000";
    bench.pass_for(5000);
    CHECK_FALSE(bench.house.integral.empty());
    bench.connect();
    bench.pass();
    CHECK(bench.house.integral.empty());
    CHECK(bench.sent("/iterm").payload == "12.3456;1700000000");
    CHECK(bench.sent("/iterm").retained);
    bench.pass_for(10'000);
    CHECK(bench.count("/iterm") == 1);
}

TEST_CASE("an integral that did not go out is not lost; a newer one takes its place") {
    Bench bench;
    bench.connect();
    bench.pass();
    bench.connection.accepts = false;
    bench.house.integral = "1.5;1700000000";
    bench.pass_for(1000);
    CHECK(bench.house.integral.empty());  // the main loop gives it only once
    CHECK(bench.count("/iterm") == 0);
    bench.connection.accepts = true;
    bench.pass_for(1000);
    CHECK(bench.count("/iterm") == 1);
    CHECK(bench.sent("/iterm").payload == "1.5;1700000000");
    bench.connection.sent.clear();
    bench.connection.go_down();
    bench.house.integral = "2.5;1700000060";
    bench.pass();  // still thinks that it is up when it asks for the values
    CHECK(bench.house.integral.empty());
    bench.pass_until_call();
    bench.connection.go_up();
    bench.pass_for(10'000);
    CHECK(bench.count("/iterm") == 1);
    CHECK(bench.sent("/iterm").payload == "2.5;1700000060");
}

TEST_CASE("F05: once the broker surely has the removal of both sensors, the application is told, and only once") {
    Bench bench;
    bench.house.live.burner_was_announced = true;
    bench.connect();
    bench.pass();
    CHECK(bench.count("burnerProt") == 2);
    bench.pass_for(59'500);
    CHECK(bench.house.live.burner_was_announced);
    bench.pass_for(1'000);
    CHECK_FALSE(bench.house.live.burner_was_announced);
    bench.pass_for(200'000);
    CHECK(Calls(bench.house.done) == Calls{"burner sensors gone"});
    CHECK(bench.count("burnerProt") == 2);
}

TEST_CASE("settings from the storage count too, although they are no changes") {
    Bench bench("");
    REQUIRE(bench.house.values.load(Id::MqttIp, std::string_view("192.0.2.9")));
    REQUIRE(bench.house.values.load(Id::MqttPort, std::int32_t{1999}));
    bench.pass_until_call();
    CHECK(bench.connection.login.address == "mqtt://192.0.2.9:1999");
}

TEST_CASE("settings are copied also if one long text has to go before the other fits") {
    Bench bench;
    const std::string text(9000, 'x');
    for (const auto& [first, second] : {std::pair(Id::MqttPass, Id::Schedule), std::pair(Id::Schedule, Id::MqttPass)}) {
        bench.set(first, "");
        bench.set(second, text);
        bench.pass_for(500);
        CHECK(bench.memory->settings.get<Id::MqttPass>() == bench.house.values.get<Id::MqttPass>());
        CHECK(bench.memory->settings.get<Id::Schedule>() == bench.house.values.get<Id::Schedule>());
    }
}

}  // namespace
