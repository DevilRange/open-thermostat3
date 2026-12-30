// The two sensors of burner protection at Home Assistant (docs/features/F05-burner-protection.md, "Home Assistant"):
// what is announced, and how they come and go.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <string>

#include "json.h"
#include "mqtt_burner_bench.h"
#include "ot3/mqtt_burner.h"

namespace {

using namespace ot3;
using ot3::test::kAnnounced;
using ot3::test::kNone;
using ot3::test::kRemoved;
using ot3::test::Names;
using Bench = ot3::test::BurnerBench;

TEST_CASE("F05: the two sensors for Home Assistant") {
    Bench bench;
    (void)bench.pass();
    CHECK(bench.sensors() == kNone);
    bench.switch_on();
    (void)bench.pass();
    CHECK(bench.sensors() == kAnnounced);
    const json::Value phase = json::parse(bench.payload(std::string(Bench::kPhaseTopic)));
    CHECK(phase["name"].text() == "Burner protection");
    CHECK(phase["unique_id"].text() == "diyless_010203040506_burnerProt");
    CHECK(phase["device_class"].text() == "enum");
    Names options;
    for (std::size_t i = 0; i < 4; ++i) {
        options.push_back(phase["options"][i].text());
    }
    CHECK(options == Names{"ready", "resting", "waiting", "stepped aside"});
    CHECK(phase["value_template"].text() ==
          "{{ (value_json.burnerProtectionNow | default({})).phase | default(none) }}");
    CHECK(phase["json_attributes_topic"].text() == phase["state_topic"].text());
    CHECK(phase["json_attributes_template"].text() ==
          "{{ dict((value_json.burnerProtectionNow | default({})).items() | rejectattr(0, 'eq', 'phase')) | tojson }}");
    const json::Value end = json::parse(bench.payload(std::string(Bench::kEndTopic)));
    CHECK(end["name"].text() == "Heating pause ends at the latest");
    CHECK(end["unique_id"].text() == "diyless_010203040506_burnerProtEnd");
    CHECK(end["device_class"].text() == "timestamp");
    CHECK(end["value_template"].text() == "{{ (value_json.burnerProtectionNow | default({})).until | default(none) }}");
    CHECK_FALSE(end.has("json_attributes_topic"));
    CHECK_FALSE(end.has("options"));
    for (const json::Value* sensor : {&phase, &end}) {
        CHECK(sensor->has("availability"));
        CHECK(sensor->has("expire_after"));
        CHECK((*sensor)["state_topic"].text() == "diyless_thermostat_010203040506/stat/things/thermostat/properties");
        for (const char* absent :
             {"state_class", "entity_category", "unit_of_measurement", "suggested_display_precision"}) {
            CHECK_FALSE(sensor->has(absent));
        }
    }
    (void)bench.pass();
    CHECK(bench.sensors() == kNone);
    bench.connect_again();
    (void)bench.pass();
    CHECK(bench.sensors() == kAnnounced);
}

TEST_CASE("F05: its two sensors come last, behind the built-in sensor's (F04)") {
    constexpr const char* kBuiltinTopic = "homeassistant/sensor/diyless_010203040506/builtinSensorTemp/config";
    Bench bench({.builtin_always_read = true, .full_log_words = false});
    bench.switch_on();
    (void)bench.pass();
    Names announced;
    for (const auto& message : bench.broker.sent) {
        if (message.topic.starts_with("homeassistant/") && !message.payload.empty()) {
            announced.push_back(message.topic);
        }
    }
    REQUIRE(announced.size() > 71);
    const Names last(announced.end() - 3, announced.end());
    CHECK(last == Names{kBuiltinTopic, std::string(Bench::kPhaseTopic), std::string(Bench::kEndTopic)});
}

TEST_CASE("F05: levels beyond the last one are off, as for the control") {
    settings::Settings settings;
    for (const int level : {0, 1, 2, 3, 4, 255}) {
        CAPTURE(level);
        settings.set<settings::Id::BurnerProt>(static_cast<std::uint8_t>(level));
        CHECK(mqtt::tells_burner_protection(settings) == (level >= 1 && level <= 3));
    }
}

TEST_CASE("F05: right after a start the sensors stay, although the control has not reported yet") {
    Bench bench;
    bench.switch_on();
    bench.live.burner = {};
    (void)bench.pass();
    CHECK(bench.sensors() == kAnnounced);
    CHECK_FALSE(json::parse(bench.payload(Bench::kState)).has(Bench::kObject));
}

TEST_CASE("F05: the sensors are announced only when it is stored that they are") {
    Bench bench;
    bench.switch_on();
    bench.live.burner_was_announced = false;
    for (int i = 0; i < 3; ++i) {
        (void)bench.pass(10'000);
        CHECK(bench.sensors() == kNone);
        CHECK(json::parse(bench.payload(Bench::kState)).has(Bench::kObject));
    }
    bench.live.burner_was_announced = true;
    (void)bench.pass();
    CHECK(bench.sensors() == kAnnounced);
}

TEST_CASE("F05: switched on again within the 60 s after the removal, the wait is over and the sensors come back") {
    Bench bench;
    bench.switch_on();
    (void)bench.pass();
    bench.switch_off();
    (void)bench.pass();
    CHECK(bench.sensors() == kRemoved);
    (void)bench.pass(59'000);
    bench.switch_on();
    (void)bench.pass();
    CHECK(bench.sensors() == kAnnounced);
    for (int i = 0; i < 20; ++i) {
        (void)bench.pass(10'000);
        CHECK_FALSE(bench.session.burner_is_withdrawn(bench.now_ms));
        CHECK(bench.sensors() == kNone);
    }
    // The next time it takes the whole 60 s again.
    bench.switch_off();
    (void)bench.pass();
    CHECK(bench.sensors() == kRemoved);
    CHECK_FALSE(bench.session.burner_is_withdrawn(bench.now_ms + 59'999));
    CHECK(bench.session.burner_is_withdrawn(bench.now_ms + 60'000));
}

TEST_CASE("F05: switched off, the sensors go at once and are not forgotten before the broker surely knows") {
    Bench bench;
    bench.switch_on();
    (void)bench.pass();
    CHECK_FALSE(bench.session.burner_is_withdrawn(bench.now_ms + 1'000'000));
    bench.switch_off();
    (void)bench.pass();
    CHECK(bench.sensors() == kRemoved);
    CHECK_FALSE(bench.session.burner_is_withdrawn(bench.now_ms + 59'999));
    CHECK(bench.session.burner_is_withdrawn(bench.now_ms + 60'000));
    (void)bench.pass();
    CHECK(bench.sensors() == kNone);

    // Lost with the connection, perhaps: again after the next login, and the time starts anew.
    (void)bench.pass(30'000);
    bench.session.disconnected();
    CHECK_FALSE(bench.session.burner_is_withdrawn(bench.now_ms + 60'000));
    bench.session.connected(bench.settings, bench.broker);
    CHECK_FALSE(bench.session.burner_is_withdrawn(bench.now_ms + 60'000));
    (void)bench.pass();
    CHECK(bench.sensors() == kRemoved);
    (void)bench.pass(59'000);
    CHECK_FALSE(bench.session.burner_is_withdrawn(bench.now_ms));
    (void)bench.pass(1'000);
    CHECK(bench.session.burner_is_withdrawn(bench.now_ms));

    // The application has forgotten it: nothing any more.
    bench.live.burner_was_announced = false;
    (void)bench.pass();
    CHECK_FALSE(bench.session.burner_is_withdrawn(bench.now_ms + 1'000'000));
    bench.connect_again();
    (void)bench.pass();
    CHECK(bench.sensors() == kNone);
}

TEST_CASE("F05: switched off while the thermostat was away from the broker or restarted, the sensors go too") {
    Bench restarted;
    restarted.live.burner_was_announced = true;
    (void)restarted.pass();
    CHECK(restarted.sensors() == kRemoved);
    // The mark is only about these two: nothing else of ours that is not offered is removed because of it.
    CHECK(std::ranges::count_if(restarted.broker.sent, [](const test::Sent& message) {
              return message.payload.empty() && message.topic.find("allback") != std::string::npos;
          }) == 0);

    Bench away;
    away.switch_on();
    (void)away.pass();
    away.session.disconnected();
    away.switch_off();
    (void)away.pass();
    away.session.connected(away.settings, away.broker);
    (void)away.pass();
    CHECK(away.sensors() == kRemoved);
}

TEST_CASE("F05: a removal that the library did not take is repeated, and counts only then") {
    Bench bench;
    bench.switch_on();
    (void)bench.pass();
    bench.switch_off();
    bench.broker.accepts = false;
    (void)bench.pass();
    CHECK_FALSE(bench.session.burner_is_withdrawn(bench.now_ms + 60'000));
    bench.broker.accepts = true;
    (void)bench.pass();
    CHECK(bench.sensors() == kRemoved);
    CHECK(bench.session.burner_is_withdrawn(bench.now_ms + 60'000));
    bench.switch_on();
    (void)bench.pass();
    CHECK(bench.sensors() == kAnnounced);
    CHECK_FALSE(bench.session.burner_is_withdrawn(bench.now_ms + 1'000'000));
}

TEST_CASE("F05: never switched on, nothing of it is sent") {
    Bench bench;
    for (int i = 0; i < 3; ++i) {
        (void)bench.pass(10'000);
        CHECK(bench.sensors() == kNone);
        CHECK_FALSE(json::parse(bench.payload(Bench::kState)).has(Bench::kObject));
        bench.connect_again();
    }
    CHECK_FALSE(bench.session.burner_is_withdrawn(bench.now_ms + 1'000'000));
}

}  // namespace
