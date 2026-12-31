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
constexpr const char* kBuiltin = "homeassistant/sensor/diyless_010203040506/intSenTemp/config";
constexpr const char* kOldBuiltin = "homeassistant/sensor/diyless_010203040506/builtinSensorTemp/config";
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

TEST_CASE("F01: with the built-in sensor as the source the sensor is there too, and stays off") {
    for (const std::int32_t source : {0, 2}) {  // built-in, Bluetooth
        CAPTURE(source);
        SessionBench bench(mqtt::MqttDeviations{});
        bench.settings.set<settings::Id::SensorFallback>(true);
        bench.settings.set<settings::Id::TempSource>(source);
        bench.session.connected(bench.settings, bench.broker);
        (void)bench.pass();
        CHECK(bench.count(kFallback) == 1);
        CHECK(json::parse(bench.payload(kState))["roomFallback"].number() == 0);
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
    for (const Row& row :
         {Row{1, 0, true}, Row{1, 1, true}, Row{1, 2, true}, Row{1, 3, true}, Row{1, 4, true}, Row{1, 5, true},
          Row{1, 6, true}, Row{1, 7, false}, Row{0, 6, false}, Row{0, 3, false}, Row{2, 3, false}, Row{3, 3, false}}) {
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

/// The built-in sensor with a good value, as the unit tells it (firmware, unit_side_broker.cpp).
void measure(SessionBench& bench, float value_c, int source) {
    bench.settings.set<settings::Id::TempSource>(static_cast<std::uint8_t>(source));
    bench.live.builtin_c = value_c;
    bench.live.builtin = {.selected = source == 0, .connected = true, .temperature_c = value_c, .last_seen_s = {}};
}

/// Never answered, or nothing good for 120 s.
void lose_builtin(SessionBench& bench) {
    bench.live.builtin_c = std::nullopt;
    bench.live.builtin.connected = false;
    bench.live.builtin.temperature_c = mqtt::kNoTemperature;
}

TEST_CASE("F04: the original's entity of the built-in sensor has a value with every room source") {
    for (const int source : {0, 1, 2, 3}) {
        CAPTURE(source);
        Bench original(kMqttOriginal);
        Bench bench(kMqttOriginal, kReportsBuiltin);
        for (Bench* each : {&original, &bench}) {
            measure(*each, 23.4F, source);
            each->settings.set<settings::Id::RoomSp>(21.5F);  // the original then announces everything again
            (void)each->pass();
        }
        // Only the place of the value is another one: name, ID, unit, class and availability stay.
        std::string expected = original.payload(kBuiltin);
        const std::string old = "{{value_json.intSenTemp}}";
        REQUIRE(expected.find(old) != std::string::npos);
        expected.replace(expected.find(old), old.size(), "{{value_json.SensorInt | default(none)}}");
        CHECK(bench.payload(kBuiltin) == expected);
        for (const char* unchanged :
             {"/intSenConnState/config", "/intSenState/config", "/mqttSenTemp/config", kState}) {
            CHECK(bench.payload(unchanged) == original.payload(unchanged));
        }
        const json::Value state = json::parse(bench.payload(kState));
        CHECK(state["SensorInt"].number() == doctest::Approx(23.4));
        CHECK(state["intSenTemp"].is_null() == (source != 0));
        CHECK(json::parse(bench.payload("/avail"))["internalSensor"].text() == "online");
        CHECK(bench.broker.too_long.empty());
    }
}

TEST_CASE("F04: a built-in sensor that stops answering is unavailable at once, and its last value is gone") {
    Bench bench(mqtt::MqttDeviations{}, kReportsBuiltin);
    measure(bench, 23.4F, 2);
    (void)bench.pass(10'000);
    REQUIRE(json::parse(bench.payload(kState)).has("SensorInt"));
    lose_builtin(bench);
    (void)bench.pass();
    CHECK(json::parse(bench.payload("/avail"))["internalSensor"].text() == "offline");
    (void)bench.pass(10'000);
    CHECK_FALSE(json::parse(bench.payload(kState)).has("SensorInt"));
    CHECK(bench.count(kBuiltin) == 0);
    measure(bench, 21.0F, 2);
    (void)bench.pass(10'000);
    CHECK(json::parse(bench.payload("/avail"))["internalSensor"].text() == "online");
    CHECK(json::parse(bench.payload(kState))["SensorInt"].number() == 21.0);
}

TEST_CASE("F04: another room source while running changes nothing for the entity") {
    Bench bench(mqtt::MqttDeviations{}, kReportsBuiltin);
    for (const int source : {0, 2, 1, 3, 0}) {
        CAPTURE(source);
        measure(bench, 23.4F, source);
        (void)bench.pass(10'000);
        CHECK(json::parse(bench.payload(kState))["SensorInt"].number() == doctest::Approx(23.4));
        CHECK(json::parse(bench.payload("/avail"))["internalSensor"].text() == "online");
        CHECK(bench.count(kBuiltin) == 0);
    }
}

/// How often the removal of our old entity was sent. Anything else on its topic is a mistake.
std::size_t removals(const SessionBench& bench) {
    for (const ot3::test::Sent& message : bench.broker.sent) {
        if (message.topic == kOldBuiltin) {
            CHECK(message.payload.empty());
            CHECK(message.retained);
        }
    }
    return bench.count(kOldBuiltin);
}

TEST_CASE("F04: the entity that 0.9.0 and 1.0.0 had is removed after every login, with both kinds of topics") {
    for (const bool topics_have_id : {true, false}) {
        CAPTURE(topics_have_id);
        SessionBench bench(mqtt::MqttDeviations{}, kReportsBuiltin);
        bench.settings.set<settings::Id::MqttIdTopics>(topics_have_id);
        for (int i = 0; i < 3; ++i) {  // MQTT is off
            (void)bench.pass(10'000);
            CHECK(bench.broker.sent.empty());
        }
        for (int login = 0; login < 2; ++login) {
            bench.session.connected(bench.settings, bench.broker);
            (void)bench.pass();
            CHECK(removals(bench) == 1);
            bench.settings.set<settings::Id::RoomSp>(20.0F + static_cast<float>(login));
            (void)bench.pass(10'000);
            CHECK(removals(bench) == 0);
            bench.session.disconnected();
        }
    }
}

TEST_CASE("F04: a removal that the library does not take is sent again") {
    SessionBench bench(mqtt::MqttDeviations{}, kReportsBuiltin);
    bench.broker.accepts = false;
    bench.session.connected(bench.settings, bench.broker);
    (void)bench.pass();
    (void)bench.pass();
    CHECK(removals(bench) == 0);  // it waits behind the first one that was refused
    bench.broker.accepts = true;
    (void)bench.pass();
    CHECK(removals(bench) == 1);
    (void)bench.pass();
    CHECK(removals(bench) == 0);
}

TEST_CASE("F04: with the switch off everything is as in the original") {
    Bench bench(kMqttOriginal);
    measure(bench, 23.4F, 2);
    bench.connect_again();
    bench.settings.set<settings::Id::RoomSp>(21.5F);
    (void)bench.pass();
    CHECK(bench.discovery() == mqtt::kWithdrawals + mqtt::kAnnouncements);
    CHECK(removals(bench) == 0);
    CHECK(json::parse(bench.payload(kBuiltin))["value_template"].text() == "{{value_json.intSenTemp}}");
}

}  // namespace
