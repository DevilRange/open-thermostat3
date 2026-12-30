#pragma once

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "client.h"
#include "mqtt_house.h"

namespace ot3::test {

using Calls = std::vector<std::string>;

/// The client between application and library.
struct ClientBench {
    explicit ClientBench(const std::string& broker = "192.0.2.7") {
        set(settings::Id::MqttIp, broker);
        set(settings::Id::MqttUser, "  user ");
        set(settings::Id::MqttPass, " secret ");
        house.values.set<settings::Id::MqttIdTopics>(true);
    }
    void set(settings::Id id, const std::string& text) { REQUIRE(house.values.set(id, std::string_view(text))); }

    void pass() {
        now_ms += mqtt::kPassMs;
        client.pass(now_ms, network);
        CHECK_FALSE(connection.waited_in_job);
    }
    void pass_for(std::uint32_t time_ms) {
        for (std::uint32_t gone_ms = 0; gone_ms < time_ms; gone_ms += mqtt::kPassMs) {
            pass();
        }
    }
    /// Until the library is asked for something. Returns the time that went by.
    std::uint32_t pass_until_call() {
        constexpr std::uint32_t kLongEnoughMs = 2'000'000;
        const std::uint32_t start_ms = now_ms;
        while (connection.calls.empty() && now_ms - start_ms < kLongEnoughMs) {
            pass();
        }
        return now_ms - start_ms;
    }
    /// Up and subscribed; the messages come with the next pass.
    void connect() {
        pass_until_call();
        connection.go_up();
        pass();
        connection.calls.clear();
    }
    [[nodiscard]] long count(std::string_view topic_part) const {
        return std::ranges::count_if(connection.sent, [&](const auto& sent) { return has(sent.topic, topic_part); });
    }
    /// The first message with this end of the topic; there has to be one.
    [[nodiscard]] FakeConnection::Sent sent(std::string_view topic_end) const {
        const auto found =
            std::ranges::find_if(connection.sent, [&](const auto& sent) { return sent.topic.ends_with(topic_end); });
        REQUIRE(found != connection.sent.end());
        return *found;
    }

    MqttHouse house;
    FakeConnection connection{house};
    std::unique_ptr<network::ClientMemory> memory = std::make_unique<network::ClientMemory>();
    network::MqttClient client{house,
                               connection,
                               {.id = mqtt::DeviceId(mqtt::MacAddress{1, 2, 3, 4, 5, 6}),
                                .origin = {.name = "test", .url = {}, .version = "9.8.7"}},
                               *memory};
    network::NetworkState network{.is_up = true, .signal_dbm = -61};
    std::uint32_t now_ms = 0xFFFF'0000;  // the counter wraps after a minute
};

}  // namespace ot3::test
