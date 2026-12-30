// The fixes that act in Session. Each test fails without its fix.
#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "json.h"
#include "mqtt_session_bench.h"

namespace {

using namespace ot3::mqtt;
using ot3::link::TrafficEntry;
using ot3::settings::Id;
using Bench = ot3::test::SessionBench;
using ot3::test::kMqttOriginal;
using ot3::test::only;

TEST_CASE("B50: the last will turns everything off and the availability replaces it") {
    Bench original;
    CHECK_FALSE(original.session.last_will(original.settings, original.buffer).has_value());

    Bench bench(only(&MqttDeviations::absence_told));
    const auto will = bench.session.last_will(bench.settings, bench.buffer);
    REQUIRE(will.has_value());
    CHECK(will->topic.view() == "diyless_thermostat_010203040506/avail");
    const ot3::json::Value offline = ot3::json::parse(std::string(will->payload));
    CHECK(offline.members().size() == 11);
    for (const auto& [name, value] : offline.members()) {
        INFO(name);
        CHECK(value.text() == "offline");
    }
    CHECK_FALSE(bench.session.last_will(bench.settings, std::span(bench.buffer).first(50)).has_value());

    bench.session.connected(bench.settings, bench.broker);
    (void)bench.pass();
    CHECK(bench.broker.sent.back().topic.ends_with("/avail"));
    CHECK(bench.broker.sent.back().retained);
    bench.session.disconnected();
    bench.session.connected(bench.settings, bench.broker);
    (void)bench.pass();
    REQUIRE(bench.broker.sent.size() == 1);
    CHECK(ot3::json::parse(bench.payload("/avail"))["climate"].text() == "online");
}

TEST_CASE("B50: an availability that the library did not take is sent again in the next pass") {
    Bench bench(only(&MqttDeviations::absence_told));
    bench.session.connected(bench.settings, bench.broker);
    bench.broker.accepts = false;
    (void)bench.pass();
    bench.broker.accepts = true;
    (void)bench.pass();
    CHECK(bench.availability() == 1);
    (void)bench.pass();
    CHECK(bench.broker.sent.empty());
}

TEST_CASE("B50: the old availability is removed when the topics change, so that it does not stay online for ever") {
    for (const bool with_id : {true, false}) {
        Bench bench(only(&MqttDeviations::absence_told));
        bench.settings.set<Id::MqttIdTopics>(with_id);
        (void)bench.session.last_will(bench.settings, bench.buffer);
        bench.session.connected(bench.settings, bench.broker);
        (void)bench.pass();
        const std::string old_topic = bench.broker.sent.back().topic;
        bench.settings.set<Id::MqttIdTopics>(!with_id);
        (void)bench.pass();
        REQUIRE(bench.availability() == 2);
        CHECK(bench.broker.sent.back().topic == old_topic);
        CHECK(bench.broker.sent.back().payload.empty());
        CHECK(bench.broker.sent.back().retained);
    }
}

TEST_CASE("B50: a farewell sends what the last will says, because the broker forgets it then") {
    for (const bool with_id : {true, false}) {
        Bench bench(only(&MqttDeviations::absence_told));
        bench.settings.set<Id::MqttIdTopics>(with_id);
        const auto will = bench.session.last_will(bench.settings, bench.buffer);
        REQUIRE(will.has_value());
        const std::string topic(will->topic.view());
        const std::string text(will->payload);
        bench.session.say_goodbye(bench.outbox);  // there is no connection yet
        CHECK(bench.broker.sent.empty());
        bench.session.connected(bench.settings, bench.broker);
        (void)bench.pass();
        bench.broker.sent.clear();
        bench.settings.set<Id::MqttIdTopics>(!with_id);  // the new broker gets the new topics, this one had the old
        bench.session.say_goodbye(bench.outbox);
        REQUIRE(bench.broker.sent.size() == 1);
        CHECK(bench.broker.sent[0].topic == topic);
        CHECK(bench.broker.sent[0].payload == text);
        CHECK(bench.broker.sent[0].retained);
    }
    Bench original;
    original.session.connected(original.settings, original.broker);
    original.session.say_goodbye(original.outbox);
    CHECK(original.broker.sent.empty());
}

TEST_CASE("B50: topics that change between the last will and the connection break it once") {
    Bench bench(only(&MqttDeviations::absence_told));
    (void)bench.session.last_will(bench.settings, bench.buffer);
    bench.settings.set<Id::MqttIdTopics>(false);
    bench.session.connected(bench.settings, bench.broker);
    CHECK(bench.session.must_reconnect(bench.settings));
    (void)bench.pass();
    CHECK(bench.broker.sent.back().topic == "diyless_thermostat_010203040506/avail");
    CHECK(bench.broker.sent.back().payload.empty());
    bench.session.disconnected();
    (void)bench.session.last_will(bench.settings, bench.buffer);
    bench.session.connected(bench.settings, bench.broker);
    CHECK_FALSE(bench.session.must_reconnect(bench.settings));

    // Without room for the last will there is none, and nothing to correct.
    (void)bench.session.last_will(bench.settings, {});
    bench.settings.set<Id::MqttIdTopics>(true);
    bench.session.connected(bench.settings, bench.broker);
    CHECK_FALSE(bench.session.must_reconnect(bench.settings));
}

TEST_CASE("B53: other limits of the boiler are announced without a change of a setting") {
    Bench bench(only(&MqttDeviations::limits_announced));
    bench.session.connected(bench.settings, bench.broker);
    (void)bench.pass();
    bench.live.boiler.ch_upper_c = 65;
    CHECK_FALSE(bench.sends_state());
    CHECK(bench.discovery() == 74);
    CHECK(ot3::json::parse(bench.payload("/ch_manual/config"))["max_temp"].number() == 65);
    CHECK(bench.state() == 0);
    (void)bench.pass();
    CHECK(bench.broker.sent.empty());
    bench.live.boiler.cooling_supported = true;  // not a matter of this fix
    (void)bench.pass();
    CHECK(bench.broker.sent.empty());
}

TEST_CASE("B54: a change of a setting announces only what reads differently, the state comes at once") {
    Bench bench(only(&MqttDeviations::only_news_announced));
    bench.session.connected(bench.settings, bench.broker);
    (void)bench.pass();
    CHECK(bench.discovery() == 74);
    bench.settings.set<Id::RoomSp>(19.0F);
    CHECK(bench.sends_state());
    CHECK(bench.discovery() == 0);
    CHECK(bench.state() == 1);
    CHECK(bench.availability() == 1);
    bench.settings.set<Id::RoomSpMax>(25);
    (void)bench.pass();
    CHECK(bench.discovery() == 1);
    CHECK(ot3::json::parse(bench.payload("/ch_auto/config"))["max_temp"].number() == 25);
    bench.settings.set<Id::HaStatePeriod>(60);
    (void)bench.pass();
    CHECK(bench.discovery() == 64);  // expire_after of the sensors
    bench.live.boiler.max_ch_setpoint_c = 60;
    CHECK_FALSE(bench.sends_state());
    CHECK(bench.discovery() == 1);
    CHECK(bench.count("/ch_manual/config") == 1);
    bench.settings.set<Id::MqttIdTopics>(false);
    (void)bench.pass();
    CHECK(bench.discovery() == kAnnouncements);
}

TEST_CASE("B54: a text with the same characters in another order counts as changed") {
    Bench bench(only(&MqttDeviations::only_news_announced));
    bench.live.boiler.ch_upper_c = 56;
    bench.session.connected(bench.settings, bench.broker);
    (void)bench.pass();
    bench.live.boiler.ch_upper_c = 65;
    (void)bench.pass();
    CHECK(bench.discovery() == 1);
    CHECK(ot3::json::parse(bench.payload("/ch_manual/config"))["max_temp"].number() == 65);
}

TEST_CASE("B54: everything is announced after every connection, in case the broker has lost it") {
    Bench bench(only(&MqttDeviations::only_news_announced));
    for (int i = 0; i < 3; ++i) {
        bench.session.connected(bench.settings, bench.broker);
        (void)bench.pass();
        CHECK(bench.discovery() == 74);
        (void)bench.pass();
        CHECK(bench.discovery() == 0);
        bench.session.disconnected();
    }
}

TEST_CASE("B54: announcements that the library did not take are sent as soon as it takes them") {
    Bench bench(only(&MqttDeviations::only_news_announced));
    bench.session.connected(bench.settings, bench.broker);
    bench.broker.accepts = false;
    (void)bench.pass();
    CHECK(bench.discovery() == 1);  // the others would be refused too
    bench.broker.accepts = true;
    (void)bench.pass();
    CHECK(bench.discovery() == 74);
    (void)bench.pass();
    CHECK(bench.discovery() == 0);
}

TEST_CASE("B54: an announcement that does not fit is not tried for ever") {
    Bench bench(only(&MqttDeviations::only_news_announced));
    std::array<char, 700> small{};
    Outbox outbox(bench.broker, small);
    bench.settings.set<Id::HaStatePeriod>(255);
    bench.session.connected(bench.settings, bench.broker);
    (void)bench.session.pass(0, bench.settings, bench.live, {}, outbox);
    const unsigned too_long = outbox.too_long();
    CHECK(too_long > 0);
    (void)bench.session.pass(kPassMs, bench.settings, bench.live, {}, outbox);
    CHECK(outbox.too_long() == too_long);
}

TEST_CASE("B57: the schedule is sent after every change of its text or its switch") {
    Bench bench(only(&MqttDeviations::changed_schedule_sent));
    bench.session.connected(bench.settings, bench.broker);
    (void)bench.pass();
    CHECK(bench.schedule() == 1);
    REQUIRE(bench.settings.set(Id::Schedule, std::string_view(R"({"mo":[]})")));
    (void)bench.pass();
    CHECK(bench.payload("/schedule") == R"({"skd_en":false,"skd":{"mo":[]}})");
    bench.settings.set<Id::ScheduleEn>(true);
    bench.broker.accepts = false;
    (void)bench.pass();
    CHECK(bench.schedule() == 1);
    bench.broker.accepts = true;
    (void)bench.pass();
    CHECK(bench.schedule() == 1);  // it was not taken before
    bench.settings.set<Id::RoomSp>(19.0F);
    (void)bench.pass();
    CHECK(bench.schedule() == 0);
}

TEST_CASE("B81: the words of the log have 8 digits") {
    const std::array<TrafficEntry, 1> log = {{{.time_ms = 1, .word = 0x300, .from_boiler = false}}};
    for (const bool all_digits : {false, true}) {
        Bench bench(kMqttOriginal, {.builtin_always_read = false, .full_log_words = all_digits});
        bench.settings.set<Id::OtMqttOut>(std::uint8_t{1});
        bench.session.connected(bench.settings, bench.broker);
        (void)bench.pass(kPassMs, log);
        CHECK(bench.payload("/otlog") == (all_digits ? "T00000300" : "T0300"));
    }
}

TEST_CASE("with all fixes a new topic setting is followed by a complete announcement and no message is lost") {
    Bench bench(MqttDeviations{}, ot3::Deviations{});
    bench.session.connected(bench.settings, bench.broker);
    (void)bench.pass();
    CHECK(bench.broker.sent.size() == 79);  // with the switch "Boost" and the built-in sensor
    CHECK(ot3::json::parse(bench.payload("/avail")).members().size() == 12);
    (void)bench.pass();
    CHECK(bench.broker.sent.empty());
    bench.settings.set<Id::MqttIdTopics>(false);
    REQUIRE(bench.session.must_reconnect(bench.settings));
    bench.session.disconnected();
    bench.session.connected(bench.settings, bench.broker);
    (void)bench.pass();
    CHECK(bench.discovery() == 76);
    CHECK(bench.state() == 1);
    CHECK(bench.broker.sent.back().topic == "diyless_thermostat/avail");
}

}  // namespace
