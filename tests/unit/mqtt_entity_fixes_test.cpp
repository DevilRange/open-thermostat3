// Entities of the original that are announced in another way: the link to the boiler (3d-16) and the vendor's weather
// service (3d-17).
#include <doctest/doctest.h>

#include <array>
#include <string>

#include "json.h"
#include "mqtt_fixes.h"
#include "mqtt_session_bench.h"

namespace {

using namespace ot3;
using ot3::test::kMqttOriginal;
using ot3::test::SessionBench;

constexpr const char* kLink = "homeassistant/binary_sensor/diyless_010203040506/otConnState/config";
constexpr const char* kState = "/stat/things/thermostat/properties";
constexpr std::array kVendorWeather = {
    "homeassistant/sensor/diyless_010203040506/dlOutSenTemp/config",
    "homeassistant/binary_sensor/diyless_010203040506/dlOutSenConnState/config",
    "homeassistant/binary_sensor/diyless_010203040506/dlOutSenState/config",
    "homeassistant/sensor/diyless_010203040506/dlOutSenLastSeen/config",
};

/// Connected, with everything sent that belongs to the login.
struct Bench : SessionBench {
    explicit Bench(const mqtt::MqttDeviations& fixes) : SessionBench(fixes) {
        session.connected(settings, broker);
        settings.set<settings::Id::RoomSp>(21.5F);
        (void)pass();
    }
};

TEST_CASE("3d-16: the entity of the link to the boiler stays available without the boiler, and says so") {
    Bench original(kMqttOriginal);
    Bench bench(mqtt::MqttDeviations{});
    // Only the availability is another one.
    std::string expected = original.payload(kLink);
    const std::string old = "{{value_json.ot}}";
    REQUIRE(expected.find(old) != std::string::npos);
    expected.replace(expected.find(old), old.size(), "{{value_json.climate}}");
    CHECK(bench.payload(kLink) == expected);

    bench.live.boiler_lost = true;
    (void)bench.pass(10'000);
    const json::Value available = json::parse(bench.payload("/avail"));
    CHECK(available["climate"].text() == "online");
    CHECK(available["ot"].text() == "offline");  // as before for every value of the boiler
    CHECK(json::parse(bench.payload(kState))["OTConnState"].number() == 0);
    bench.live.boiler_lost = false;
    (void)bench.pass(10'000);
    CHECK(json::parse(bench.payload("/avail"))["ot"].text() == "online");
    CHECK(json::parse(bench.payload(kState))["OTConnState"].number() == 1);
}

TEST_CASE("3d-16: the entities of the boiler's values keep their availability") {
    Bench bench(mqtt::MqttDeviations{});
    for (const char* entity : {"/otCHTemperature/config", "/otFaultFlags/config", "/otDhwTemp/config"}) {
        CHECK(bench.payload(entity).find("{{value_json.ot}}") != std::string::npos);
    }
}

TEST_CASE("3d-17: the entities of the vendor's weather service are removed after every login") {
    Bench bench(mqtt::MqttDeviations{});
    for (const int source : {0, 3}) {  // 3: the service, which an old backup can still bring
        CAPTURE(source);
        bench.settings.set<settings::Id::OutTempSrc>(static_cast<std::uint8_t>(source));
        bench.session.disconnected();
        bench.session.connected(bench.settings, bench.broker);
        (void)bench.pass(10'000);
        for (const char* topic : kVendorWeather) {
            CAPTURE(topic);
            CHECK(bench.count(topic) == 1);
            CHECK(bench.payload(topic).empty());
        }
        (void)bench.pass(10'000);
        for (const char* topic : kVendorWeather) {
            CHECK(bench.count(topic) == 0);
        }
    }
    for (const char* key : {"diylessOutSenState", "diylessOutSenTemp"}) {
        CHECK(json::parse(bench.payload(kState)).has(key));
    }
}

TEST_CASE("3d-16, 3d-17: with the switches off everything is announced as in the original") {
    Bench bench(kMqttOriginal);
    CHECK(bench.payload(kLink).find("{{value_json.ot}}") != std::string::npos);
    for (const char* topic : kVendorWeather) {
        CHECK_FALSE(bench.payload(topic).empty());
    }
}

}  // namespace
