// Burner protection (F05) has no switch among the deviations: its own setting is off by default. While it is off and
// has never been on, every message has to be the recorded one, although the control counts burns and pauses all the
// time.
#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <vector>

#include "mqtt_bench.h"
#include "ot3/mqtt_session.h"

namespace {

using namespace ot3;
using ot3::json::Value;
using ot3::test::JsonComparison;
using ot3::test::RecordingBroker;

/// What the control has to say after a day, with the protection off.
control::BurnerReport report_while_off() {
    control::BurnerReport report;
    report.hint = control::BurnerHint::NoFlameReported;
    report.pause_count = 1;
    report.pauses[0] = {.start_s = 100, .held_minutes = 12};
    report.now_s = 90'000;
    report.day = {.hours = 24, .pauses = 1, .paused_minutes = 12, .heating_starts = 9, .burn_average_minutes = 11};
    return report;
}

/// Everything that a session sends in half a minute, with a new connection in between and a setting that changes.
std::vector<std::string> sent_in_a_while(const mqtt::MqttDeviations& fixes, const control::BurnerReport& report) {
    const auto settings = std::make_unique<settings::Settings>();
    mqtt::LiveValues live = ot3::test::live_after_start();
    ot3::test::set_boiler_values(live);
    live.burner = report;
    mqtt::Session session(ot3::test::kDevice, ot3::test::kOrigin, fixes, ot3::test::kLinkOriginal);
    RecordingBroker broker;
    ot3::test::MessageBuffer buffer{};
    mqtt::Outbox outbox(broker, buffer);
    for (std::uint32_t now_ms = 5'000; now_ms < 35'000; now_ms += mqtt::kPassMs) {
        if (now_ms == 5'000 || now_ms == 20'000) {
            session.disconnected();
            session.connected(*settings, broker);
        }
        if (now_ms == 12'000) {
            settings->set<settings::Id::RoomSp>(21.5F);
        }
        live.uptime_s = now_ms / 1000;
        session.pass(now_ms, *settings, live, {}, outbox);
        CHECK_FALSE(session.burner_is_withdrawn(now_ms));
    }
    std::vector<std::string> texts;
    for (const RecordingBroker::Sent& message : broker.sent) {
        texts.push_back(message.topic + (message.retained ? " retained " : " ") + message.payload);
    }
    return texts;
}

std::vector<std::string> names_of(const Value& object) {
    std::vector<std::string> names;
    for (const auto& [name, value] : object.members()) {
        names.push_back(name);
    }
    return names;
}

TEST_CASE("F05 off: after the login the recorded messages go out, one after the other, and no other one") {
    const Value& discovery = ot3::test::mqtt_vectors()["discovery"];
    const Value& first = ot3::test::mqtt_vectors()["first_state_messages"];
    const auto settings = std::make_unique<settings::Settings>();
    mqtt::LiveValues live = ot3::test::live_after_start();
    live.burner = report_while_off();
    mqtt::Session session(ot3::test::kDevice, ot3::test::kOrigin, ot3::test::kMqttOriginal, ot3::test::kLinkOriginal);
    RecordingBroker broker;
    ot3::test::MessageBuffer buffer{};
    mqtt::Outbox outbox(broker, buffer);
    session.connected(*settings, broker);
    session.pass(5'000, *settings, live, {}, outbox);

    std::vector<const Value*> recorded;
    for (std::size_t row = 1; row < discovery.size(); ++row) {
        recorded.push_back(&discovery[row]);
    }
    for (std::size_t row = 0; row < first.size(); ++row) {
        recorded.push_back(&first[row]);
    }
    REQUIRE(broker.sent.size() == recorded.size());
    JsonComparison comparison;
    for (std::size_t i = 0; i < recorded.size(); ++i) {
        const Value& expected = (*recorded[i])[1];
        const RecordingBroker::Sent& sent = broker.sent[i];
        CAPTURE(sent.topic);
        comparison.same_text("topic", (*recorded[i])[0].text(), sent.topic);
        if (sent.payload.empty()) {
            CHECK(expected.text().empty());
            continue;
        }
        const Value actual = json::parse(sent.payload);
        CHECK(names_of(actual) == names_of(expected));
        comparison.same(sent.topic, expected, actual);
    }
    comparison.finish(1737);
}

TEST_CASE("F05 off: what the control counts meanwhile changes no message by a single character") {
    for (const mqtt::MqttDeviations& fixes : {ot3::test::kMqttOriginal, mqtt::MqttDeviations{}}) {
        const std::vector<std::string> without = sent_in_a_while(fixes, {});
        CHECK(without.size() > 80);
        CHECK(sent_in_a_while(fixes, report_while_off()) == without);
    }
}

}  // namespace
