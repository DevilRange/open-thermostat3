// When the messages for our own entities are sent: the hold (F09), the fallback of the room sensor
// (F01), that of the outside temperature (decision 65) and the built-in sensor (F04).
#include <doctest/doctest.h>

#include <optional>
#include <string>

#include "json.h"
#include "mqtt_fixes.h"
#include "mqtt_session_bench.h"

namespace {

using namespace ot3;
using ot3::test::kMqttOriginal;
using ot3::test::kPassMs;
using ot3::test::only;
using ot3::test::SessionBench;
using schedule::HoldMode;

constexpr const char* kBoost = "homeassistant/switch/diyless_010203040506/boost/config";
constexpr const char* kFallback = "homeassistant/binary_sensor/diyless_010203040506/roomFallback/config";
constexpr const char* kOutside = "homeassistant/binary_sensor/diyless_010203040506/outsideFallback/config";
constexpr const char* kBuiltin = "homeassistant/sensor/diyless_010203040506/builtinSensorTemp/config";
constexpr const char* kState = "/stat/things/thermostat/properties";

const mqtt::HoldReport kBoosting{.mode = HoldMode::Boost, .temperature_c = 23.0F, .until_s = 1767618000};

/// Connected, and everything that comes after that is sent.
struct Bench : SessionBench {
    explicit Bench(const mqtt::MqttDeviations& fixes, const Deviations& link_fixes = ot3::test::kLinkOriginal)
        : SessionBench(fixes, link_fixes) {
        session.connected(settings, broker);
        (void)pass();
        (void)pass();
    }
    void connect_again() {
        session.disconnected();
        session.connected(settings, broker);
    }
};

TEST_CASE("F09: the state is sent as soon as the hold changes, and only then") {
    Bench bench(only(&mqtt::MqttDeviations::boost_from_mqtt));
    CHECK_FALSE(bench.sends_state());
    bench.live.hold = kBoosting;
    CHECK(bench.sends_state());
    CHECK(json::parse(bench.payload(kState))["holdMode"].text() == "boost");
    CHECK_FALSE(bench.sends_state());
    bench.live.hold.until_s += 60;
    CHECK(bench.sends_state());
    bench.live.hold = {};
    CHECK(bench.sends_state());
    CHECK(json::parse(bench.payload(kState))["holdMode"].text() == "off");
    CHECK_FALSE(bench.sends_state());
}

TEST_CASE("F09: a changed hold is sent again until the library takes it, and after a lost connection") {
    Bench bench(only(&mqtt::MqttDeviations::boost_from_mqtt));
    bench.live.hold = kBoosting;
    bench.broker.accepts = false;
    CHECK(bench.sends_state());
    CHECK(bench.sends_state(1000));
    bench.broker.accepts = true;
    CHECK(bench.sends_state(1000));
    CHECK_FALSE(bench.sends_state());

    bench.session.disconnected();
    bench.live.hold = {};
    CHECK_FALSE(bench.sends_state());
    bench.session.connected(bench.settings, bench.broker);
    CHECK(bench.sends_state());
    CHECK(json::parse(bench.payload(kState))["holdMode"].text() == "off");
}

TEST_CASE("F09: a state that does not fit is not tried again in every pass") {
    Bench bench(only(&mqtt::MqttDeviations::boost_from_mqtt));
    mqtt::Outbox small(bench.broker, std::span(bench.buffer).first(100));
    bench.live.hold = kBoosting;
    for (int i = 0; i < 4; ++i) {
        bench.now_ms += kPassMs;
        (void)bench.session.pass(bench.now_ms, bench.settings, bench.live, {}, small);
    }
    CHECK(bench.broker.too_long.size() == 1);
}

TEST_CASE("F09: without the switch a hold is not told and there is no switch in Home Assistant") {
    Bench bench(kMqttOriginal);
    bench.live.hold = kBoosting;
    CHECK_FALSE(bench.sends_state());
    bench.connect_again();
    bench.settings.set<settings::Id::RoomSp>(21.5F);
    (void)bench.pass();
    CHECK(bench.discovery() == mqtt::kWithdrawals + mqtt::kAnnouncements);
    CHECK(bench.count(kBoost) == 0);
    CHECK_FALSE(json::parse(bench.payload(kState)).has("holdMode"));
}

TEST_CASE("F01: Home Assistant only gets the sensor while the fallback is switched on") {
    for (const mqtt::MqttDeviations& fixes : {kMqttOriginal, only(&mqtt::MqttDeviations::only_news_announced)}) {
        Bench bench(fixes);
        const auto change_a_setting = [&] {
            bench.settings.set<settings::Id::RoomSp>(bench.settings.get<settings::Id::RoomSp>() + 0.5F);
            (void)bench.pass();
        };
        change_a_setting();
        CHECK(bench.count(kFallback) == 0);
        CHECK_FALSE(json::parse(bench.payload(kState)).has("roomFallback"));

        bench.settings.set<settings::Id::SensorFallback>(true);
        change_a_setting();
        const json::Value sensor = json::parse(bench.payload(kFallback));
        CHECK(sensor["unique_id"].text() == "diyless_010203040506_roomFallback");
        CHECK(sensor["device_class"].text() == "problem");
        CHECK(sensor["value_template"].text() == "{{value_json.roomFallback | default(false)}}");
        CHECK(sensor["payload_on"].number() == 1);
        CHECK(json::parse(bench.payload(kState))["roomFallback"].number() == 0);

        bench.live.room_fallback = true;
        change_a_setting();
        CHECK(json::parse(bench.payload(kState))["roomFallback"].number() == 1);

        // Switched off: an empty retained message removes it, once.
        bench.settings.set<settings::Id::SensorFallback>(false);
        change_a_setting();
        REQUIRE(bench.count(kFallback) == 1);
        CHECK(bench.payload(kFallback).empty());
        CHECK_FALSE(json::parse(bench.payload(kState)).has("roomFallback"));
        change_a_setting();
        CHECK(bench.count(kFallback) == 0);
    }
}

/// The heating curve with the vendor's weather service, which never has a value.
void choose_curve(Bench& bench) {
    bench.settings.set<settings::Id::HeatingAlgo>(1);
    bench.settings.set<settings::Id::OutTempSrc>(3);
}

TEST_CASE("Home Assistant is told where the outside temperature of the heating curve comes from") {
    using Origin = control::CurveOutside::Origin;
    Bench bench(only(&mqtt::MqttDeviations::outside_fallback_told));
    choose_curve(bench);
    (void)bench.pass();
    const json::Value sensor = json::parse(bench.payload(kOutside));
    CHECK(sensor["unique_id"].text() == "diyless_010203040506_outsideFallback");
    CHECK(sensor["name"].text() == "Outside Temperature Fallback");
    CHECK(sensor["device_class"].text() == "problem");
    CHECK(sensor["value_template"].text() == "{{value_json.curveOutsideState == 'assumed'}}");
    CHECK(sensor["json_attributes_topic"].text() == sensor["state_topic"].text());
    CHECK(sensor["json_attributes_template"].text() ==
          "{{ {'outside_value': value_json.curveOutsideState | default(none)} | tojson }}");

    struct Row {
        Origin origin;
        const char* text;
    };
    for (const Row& row : {Row{Origin::Live, "live"}, Row{Origin::Last, "last"}, Row{Origin::Assumed, "assumed"},
                           Row{Origin::None, "none"}}) {
        bench.live.curve_outside = row.origin;
        (void)bench.pass(10'000);
        const json::Value state = json::parse(bench.payload(kState));
        CHECK(state["curveOutsideState"].text() == row.text);
        CHECK(state["OutsideTemp"].is_null());  // unknown stays unknown, it never becomes 0
    }
}

TEST_CASE("the sensor for the outside temperature is only there while the curve can be without a value") {
    struct Row {
        int algorithm;
        int source;
        bool is_there;
    };
    for (const Row& row : {Row{1, 0, true}, Row{1, 1, false}, Row{1, 2, true}, Row{1, 3, true}, Row{1, 4, true},
                           Row{1, 5, true}, Row{1, 6, false}, Row{0, 3, false}, Row{2, 3, false}, Row{3, 3, false}}) {
        INFO(row.algorithm, " ", row.source);
        Bench bench(mqtt::MqttDeviations{});
        bench.settings.set<settings::Id::HeatingAlgo>(static_cast<std::uint8_t>(row.algorithm));
        bench.settings.set<settings::Id::OutTempSrc>(static_cast<std::uint8_t>(row.source));
        (void)bench.pass(10'000);
        CHECK(bench.count(kOutside) == (row.is_there ? 1 : 0));
        CHECK(json::parse(bench.payload(kState)).has("curveOutsideState") == row.is_there);
    }
    Bench bench(mqtt::MqttDeviations{});
    choose_curve(bench);
    (void)bench.pass();
    CHECK_FALSE(bench.payload(kOutside).empty());
    bench.settings.set<settings::Id::HeatingAlgo>(0);
    (void)bench.pass();
    REQUIRE(bench.count(kOutside) == 1);
    CHECK(bench.payload(kOutside).empty());
}

TEST_CASE("without the switch nothing tells of the outside temperature that is missing, as in the original") {
    Bench bench(kMqttOriginal);
    choose_curve(bench);
    bench.live.curve_outside = control::CurveOutside::Origin::Assumed;
    (void)bench.pass(10'000);
    CHECK(bench.count(kOutside) == 0);
    CHECK_FALSE(json::parse(bench.payload(kState)).has("curveOutsideState"));
}

TEST_CASE("F01: a sensor that was given up without a connection is removed after the next one") {
    Bench bench(mqtt::MqttDeviations{});
    bench.settings.set<settings::Id::SensorFallback>(true);
    (void)bench.pass();
    CHECK(bench.count(kFallback) == 1);
    bench.session.disconnected();
    bench.settings.set<settings::Id::SensorFallback>(false);
    (void)bench.pass();
    bench.session.connected(bench.settings, bench.broker);
    (void)bench.pass();
    REQUIRE(bench.count(kFallback) == 1);
    CHECK(bench.payload(kFallback).empty());
    bench.connect_again();
    (void)bench.pass();
    CHECK(bench.count(kFallback) == 0);
    CHECK(bench.count(kBoost) == 1);
}

constexpr Deviations kReportsBuiltin{.builtin_always_read = true, .full_log_words = false};

TEST_CASE("F04: Home Assistant gets the built-in sensor, whatever the room source is") {
    Bench bench(kMqttOriginal, kReportsBuiltin);
    bench.settings.set<settings::Id::TempSource>(std::uint8_t{2});  // not the built-in one
    bench.live.builtin_c = 23.4F;
    (void)bench.pass();
    CHECK(bench.discovery() == mqtt::kWithdrawals + mqtt::kAnnouncements + 1);
    CHECK(bench.broker.too_long.empty());
    const json::Value sensor = json::parse(bench.payload(kBuiltin));
    CHECK(sensor["name"].text() == "Built-in sensor temperature");
    CHECK(sensor["unique_id"].text() == "diyless_010203040506_builtinSensorTemp");
    CHECK(sensor["device_class"].text() == "temperature");
    CHECK(sensor["state_class"].text() == "measurement");
    CHECK(sensor["unit_of_measurement"].text() == "°C");
    CHECK(sensor["entity_category"].text() == "diagnostic");
    CHECK(sensor["value_template"].text() == "{{value_json.SensorInt | default(none)}}");
    CHECK(json::parse(bench.payload(kState))["SensorInt"].number() == doctest::Approx(23.4));

    // As available as the original's own: gone with the thermostat, not with the sensor.
    const json::Value uptime = json::parse(bench.payload("/uptime/config"));
    CHECK(sensor["availability"]["value_template"].text() == uptime["availability"]["value_template"].text());
    CHECK(sensor["availability"]["topic"].text() == uptime["availability"]["topic"].text());
    CHECK(sensor["expire_after"].number() == uptime["expire_after"].number());
    CHECK(sensor["state_topic"].text() == uptime["state_topic"].text());
}

TEST_CASE("F04: without a good reading there is no value, and the entity stays") {
    Bench bench(mqtt::MqttDeviations{}, kReportsBuiltin);
    bench.live.builtin_c = 23.4F;
    (void)bench.pass(10'000);
    REQUIRE(json::parse(bench.payload(kState)).has("SensorInt"));
    bench.live.builtin_c = std::nullopt;
    (void)bench.pass(10'000);
    CHECK_FALSE(json::parse(bench.payload(kState)).has("SensorInt"));
    CHECK(bench.count(kBuiltin) == 0);
    bench.connect_again();
    (void)bench.pass();
    CHECK_FALSE(bench.payload(kBuiltin).empty());
}

TEST_CASE("F04: with the switch off nothing is said about the entity, as in the original") {
    Bench bench(kMqttOriginal);
    bench.live.builtin_c = 23.4F;
    bench.connect_again();
    bench.settings.set<settings::Id::RoomSp>(21.5F);
    (void)bench.pass();
    CHECK(bench.discovery() == mqtt::kWithdrawals + mqtt::kAnnouncements);
    CHECK(bench.count(kBuiltin) == 0);
}

}  // namespace
