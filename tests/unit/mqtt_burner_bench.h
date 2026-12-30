#pragma once

#include <doctest/doctest.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "json.h"
#include "mqtt_session_bench.h"

namespace ot3::test {

/// A connected session, for what is told of burner protection (F05).
struct BurnerBench : SessionBench {
    static constexpr std::string_view kPhaseTopic = "homeassistant/sensor/diyless_010203040506/burnerProt/config";
    static constexpr std::string_view kEndTopic = "homeassistant/sensor/diyless_010203040506/burnerProtEnd/config";
    static constexpr const char* kState = "/stat/things/thermostat/properties";
    static constexpr const char* kObject = "burnerProtectionNow";

    explicit BurnerBench(const Deviations& link_fixes = kLinkOriginal)
        : SessionBench(mqtt::MqttDeviations{}, link_fixes) {
        session.connected(settings, broker);
    }

    void switch_on() {
        settings.set<settings::Id::BurnerProt>(std::uint8_t{2});
        live.burner_was_announced = true;  // as the application does it
        live.burner.is_on = true;
    }
    void switch_off() {
        settings.set<settings::Id::BurnerProt>(std::uint8_t{0});
        live.burner.is_on = false;
    }
    void connect_again() {
        session.disconnected();
        session.connected(settings, broker);
    }
    json::Value object() {
        (void)pass(10'000);
        const json::Value state = json::parse(payload(kState));
        REQUIRE(state.has(kObject));
        return state[kObject];
    }
    /// How many of the two sensors were announced and how many removed in the last pass.
    [[nodiscard]] std::pair<int, int> sensors() const {
        std::pair<int, int> seen;
        for (const Sent& message : broker.sent) {
            if (message.topic == kPhaseTopic || message.topic == kEndTopic) {
                CHECK(message.retained);
                (message.payload.empty() ? seen.second : seen.first) += 1;
            }
        }
        return seen;
    }
};

/// Results of BurnerBench::sensors().
inline constexpr std::pair kNone{0, 0};
inline constexpr std::pair kAnnounced{2, 0};
inline constexpr std::pair kRemoved{0, 2};

using Names = std::vector<std::string>;

}  // namespace ot3::test
