// 03-mqtt.json: when something is sent, and what is subscribed to.
#include "ot3/mqtt_session.h"

#include <doctest/doctest.h>

#include <map>
#include <memory>
#include <string>

#include "mqtt_bench.h"

namespace {

using namespace ot3;
using ot3::json::Value;
using ot3::test::JsonComparison;
using ot3::test::RecordingBroker;

constexpr std::string_view kBase = "diyless_thermostat_A1B2C3D4E5F6";

/// The messages of one pass as the file counts them: those of the discovery together, the others by topic.
std::map<std::string, int> counted(const RecordingBroker& broker) {
    std::map<std::string, int> result;
    for (const RecordingBroker::Sent& message : broker.sent) {
        const bool is_discovery = message.topic.starts_with("homeassistant/");
        CHECK(message.retained == is_discovery);
        if (is_discovery) {
            ++result["homeassistant/... "];
        } else {
            REQUIRE(message.topic.starts_with(kBase));
            ++result["~" + message.topic.substr(kBase.size())];
        }
    }
    return result;
}

TEST_CASE("03-mqtt.json: messages_over_time") {
    constexpr std::uint32_t kStartMs = 5000;
    const Value& rows = ot3::test::mqtt_vectors()["messages_over_time"]["rows"];
    REQUIRE(rows.size() == 9);
    const auto settings = std::make_unique<settings::Settings>();
    mqtt::LiveValues live = ot3::test::live_after_start();
    mqtt::Session session(ot3::test::kDevice, ot3::test::kOrigin, ot3::test::kMqttOriginal, ot3::test::kLinkOriginal);
    RecordingBroker broker;
    ot3::test::MessageBuffer buffer{};
    mqtt::Outbox outbox(broker, buffer);
    session.connected(*settings, broker);

    JsonComparison comparison;
    std::size_t row = 0;
    for (std::uint32_t passed_ms = 0; passed_ms <= 36'000; passed_ms += mqtt::kPassMs) {
        if (passed_ms == 21'000) {
            settings->set<settings::Id::ScheduleEn>(true);
        }
        if (passed_ms == 31'000) {
            REQUIRE(settings->set(settings::Id::Schedule, std::string_view(R"({"mo":[]})")));
        }
        broker.sent.clear();
        live.uptime_s = (kStartMs + passed_ms) / 1000;
        session.pass(kStartMs + passed_ms, *settings, live, {}, outbox);
        if (broker.sent.empty()) {
            continue;
        }
        REQUIRE(row < rows.size());
        const std::string place = "at " + std::to_string(passed_ms) + " ms";
        comparison.same(place, rows[row][0], Value(static_cast<double>(passed_ms) / 1000.0));
        std::vector<std::pair<std::string, Value>> sent;
        for (const auto& [topic, count] : counted(broker)) {
            sent.emplace_back(topic, Value(static_cast<double>(count)));
        }
        comparison.same(place, rows[row][1], Value(std::move(sent)));
        ++row;
    }
    CHECK(row == rows.size());
    CHECK(outbox.too_long() == 0);
    comparison.finish(9 + 19);
}

TEST_CASE("03-mqtt.json: messages_in_10_s") {
    constexpr std::uint32_t kStartMs = 5500;  // so that the uptime changes 10 times in the 10 s
    const Value& rows = ot3::test::mqtt_vectors()["messages_in_10_s"];
    REQUIRE(rows.size() == 4);
    JsonComparison comparison;
    for (std::size_t row = 1; row < rows.size(); ++row) {
        const auto settings = std::make_unique<settings::Settings>();
        settings->set<settings::Id::HaStatePeriod>(rows[row][0].integer<std::uint8_t>());
        mqtt::LiveValues live = ot3::test::live_after_start();
        mqtt::Session session(ot3::test::kDevice, ot3::test::kOrigin, ot3::test::kMqttOriginal,
                              ot3::test::kLinkOriginal);
        RecordingBroker broker;
        ot3::test::MessageBuffer buffer{};
        mqtt::Outbox outbox(broker, buffer);
        session.connected(*settings, broker);
        for (std::uint32_t passed_ms = 0; passed_ms < 10'000; passed_ms += mqtt::kPassMs) {
            live.uptime_s = (kStartMs + passed_ms) / 1000;
            session.pass(kStartMs + passed_ms, *settings, live, {}, outbox);
        }
        std::map<std::string, int> sent = counted(broker);
        const std::string place = "HaStatePeriod " + std::to_string(rows[row][0].integer<int>());
        comparison.same(place, rows[row][1], Value(static_cast<double>(sent["~/stat/things/thermostat/properties"])));
        comparison.same(place, rows[row][2], Value(static_cast<double>(sent["~/avail"])));
    }
    comparison.finish(6);
}

/// The topic on which the original accepts a pushed temperature.
Value topic_listened_for(settings::Settings& settings, std::string_view command, mqtt::Order::Kind kind) {
    std::vector<Value> accepted;
    for (const bool with_id : {true, false}) {
        const mqtt::Topic topic = mqtt::Topics(ot3::test::kDevice, with_id).command(command);
        const mqtt::Order order = mqtt::take_message(settings, ot3::test::kRecipient, {topic.view(), "20", false}, {},
                                                     ot3::test::kCommandsOriginal);
        if (order.kind == kind) {
            accepted.emplace_back(std::string(topic.view()));
        }
    }
    REQUIRE(accepted.size() == 1);
    return accepted[0];
}

// The spec (4.1) also names the topic of the integral, which the file leaves out.
TEST_CASE("03-mqtt.json: subscriptions") {
    const Value& rows = ot3::test::mqtt_vectors()["subscriptions"];
    REQUIRE(rows.size() == 4);
    REQUIRE(rows[0].size() == 5);
    const std::string integral = std::string(kBase) + "/iterm";
    const auto settings = std::make_unique<settings::Settings>();
    const mqtt::LiveValues live = ot3::test::live_after_start();
    mqtt::Session session(ot3::test::kDevice, ot3::test::kOrigin, ot3::test::kMqttOriginal, ot3::test::kLinkOriginal);
    RecordingBroker broker;
    ot3::test::MessageBuffer buffer{};
    mqtt::Outbox outbox(broker, buffer);
    JsonComparison comparison;
    int broken = 0;
    std::uint32_t now_ms = 5000;
    const auto pass = [&] {
        session.pass(now_ms, *settings, live, {}, outbox);
        now_ms += mqtt::kPassMs;
        if (session.must_reconnect(*settings)) {
            session.disconnected();
            ++broken;
        }
    };
    const auto compare = [&](std::size_t row) {
        const std::string event = rows[row][0].text();
        std::vector<Value> others;
        for (const std::string& topic : broker.subscribed) {
            if (topic != integral) {
                others.emplace_back(topic);
            }
        }
        comparison.same(event, rows[row][1], Value(std::move(others)));
        comparison.same(event, rows[row][2], Value(static_cast<double>(broken)));
        comparison.same(event, rows[row][3],
                        topic_listened_for(*settings, "temperature", mqtt::Order::Kind::RoomTemperature));
        comparison.same(event, rows[row][4],
                        topic_listened_for(*settings, "outside_temperature", mqtt::Order::Kind::OutsideTemperature));
        broker.subscribed.clear();
        broken = 0;
    };

    session.connected(*settings, broker);
    CHECK(broker.subscribed.back() == integral);
    pass();
    compare(1);

    settings->set<settings::Id::MqttIdTopics>(false);
    pass();
    pass();
    CHECK(broker.subscribed.empty());
    compare(2);

    session.connected(*settings, broker);
    CHECK(broker.subscribed.back() == integral);
    pass();
    compare(3);
    comparison.finish(2 + (3 * 3));
}

}  // namespace
