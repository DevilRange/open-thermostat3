#pragma once

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "json.h"
#include "mqtt_fixes.h"
#include "ot3/mqtt_session.h"

namespace ot3::test {

using link::TrafficEntry;
using mqtt::kPassMs;
using settings::Id;

/// Off are those that change messages.
inline constexpr Deviations kLinkOriginal{.builtin_always_read = false, .full_log_words = false};

struct Sent {
    std::string topic;
    std::string payload;
    bool retained;
};

class FakeBroker final : public mqtt::Broker {
public:
    [[nodiscard]] bool publish(const mqtt::Message& message) override {
        sent.push_back({std::string(message.topic), std::string(message.payload), message.retained});
        return accepts;
    }
    void subscribe(std::string_view filter) override { subscribed.emplace_back(filter); }
    void report_too_long(std::string_view topic) override { too_long.emplace_back(topic); }

    bool accepts = true;
    std::vector<Sent> sent;
    std::vector<std::string> subscribed;
    std::vector<std::string> too_long;
};

/// A session with a stand-in for the broker. Every fix is off unless the test chooses otherwise.
struct SessionBench {
    explicit SessionBench(const mqtt::MqttDeviations& fixes = kMqttOriginal,
                          const Deviations& link_fixes = kLinkOriginal)
        : session(id, {.name = "a", .url = "b", .version = "c"}, fixes, link_fixes) {}

    /// One pass after `step_ms`; `sent` has only its messages.
    bool pass(std::uint32_t step_ms = kPassMs, std::span<const TrafficEntry> log = {}) {
        now_ms += step_ms;
        live.uptime_s = now_ms / 1000;
        broker.sent.clear();
        return session.pass(now_ms, settings, live, log, outbox);
    }
    /// Whether a pass sends the state.
    bool sends_state(std::uint32_t step_ms = kPassMs) {
        (void)pass(step_ms);
        return state() == 1;
    }
    [[nodiscard]] std::size_t count(const std::string& end_of_topic) const {
        return static_cast<std::size_t>(std::ranges::count_if(
            broker.sent, [&](const Sent& message) { return message.topic.ends_with(end_of_topic); }));
    }
    [[nodiscard]] std::size_t discovery() const { return count("/config"); }
    [[nodiscard]] std::size_t state() const { return count("/stat/things/thermostat/properties"); }
    [[nodiscard]] std::size_t schedule() const { return count("/properties/schedule"); }
    [[nodiscard]] std::size_t availability() const { return count("/avail"); }
    [[nodiscard]] std::string payload(const std::string& end_of_topic) const {
        for (const Sent& message : broker.sent) {
            if (message.topic.ends_with(end_of_topic)) {
                return message.payload;
            }
        }
        FAIL("not sent: " << end_of_topic);
        return {};
    }

    mqtt::DeviceId id{mqtt::MacAddress{1, 2, 3, 4, 5, 6}};
    settings::Settings settings;
    mqtt::LiveValues live;
    FakeBroker broker;
    std::array<char, mqtt::kMessageBuffer> buffer{};
    mqtt::Outbox outbox{broker, buffer};
    mqtt::Session session;
    std::uint32_t now_ms = 0xFFFFFF00;  // the counter wraps in the first pass
};

}  // namespace ot3::test
