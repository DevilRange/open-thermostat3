// Decision 72 in the whole unit: what the broker had kept comes with every login, and nobody knows how old it is.
#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "cases/broker_rig.h"
#include "commands.h"
#include "ot3/mqtt_topics.h"

namespace {

using ot3::device_test::BrokerRig;
using ot3::network::Retained;
using ot3::settings::Id;

constexpr std::string_view kState = "/stat/things/thermostat/properties";
constexpr std::uint32_t kStatePeriodMs = 5'000;
constexpr std::uint32_t kLimitMs = 960'000;

class NoCrypto final : public ot3::network::Crypto {
public:
    void fill_with_random(std::span<std::uint8_t> /*target*/) override { FAIL("no password was sent"); }
    void start_hash() override { FAIL("no password was sent"); }
    void add_to_hash(std::span<const std::uint8_t> /*piece*/) override {}
    [[nodiscard]] ot3::network::Digest finish_hash() override { return {}; }
};

/// The broker's side of the commands.
class Sender {
public:
    explicit Sender(BrokerRig& rig) : commands_(rig.unit.unit(), crypto_, id_, memory_) {}

    void send(std::string_view name, std::string_view payload) { hand_out(name, payload, false); }
    /// As at a login.
    void hand_out_kept(std::string_view name, std::string_view payload) { hand_out(name, payload, true); }

private:
    void hand_out(std::string_view name, std::string_view payload, bool is_kept) {
        const ot3::mqtt::Topic topic = ot3::mqtt::Topics(id_, true).command(name);
        commands_.take(
            {.topic = topic.view(), .payload = payload, .total = payload.size(), .retained = Retained(is_kept)});
    }

    ot3::mqtt::DeviceId id_{ot3::mqtt::MacAddress{1, 2, 3, 4, 5, 6}};
    NoCrypto crypto_;
    std::vector<char> memory_ = std::vector<char>(ot3::mqtt::kLongestIncoming);
    ot3::network::Commands commands_;
};

bool tells(const BrokerRig& rig, std::string_view piece) {
    return rig.broker.last(kState).find(piece) != std::string::npos;
}

void check_room(BrokerRig& rig, std::string_view temperature, bool has_failed) {
    rig.work_for(kStatePeriodMs + 1'000);
    CHECK(tells(rig, "\"mqttSenTemp\":" + std::string(temperature) + ","));
    CHECK(tells(rig, has_failed ? "\"SensorError\":true" : "\"SensorError\":false"));
}

}  // namespace

TEST_CASE("a room temperature that the broker had kept serves once after a start, not again at every login") {
    BrokerRig::run({}, 4'000'000, [](BrokerRig& rig) {
        const auto sender = std::make_unique<Sender>(rig);
        rig.unit.values.set<Id::TempSource>(1);
        rig.work_for(10'000);
        sender->hand_out_kept("temperature", "5");
        check_room(rig, "5", false);
        for (int login = 0; login < 3; ++login) {
            rig.work_for(300'000);
            sender->hand_out_kept("temperature", "5");
        }
        check_room(rig, "5", false);  // 912 s old
        rig.work_for(kLimitMs - 900'000);
        check_room(rig, "null", true);
        sender->hand_out_kept("temperature", "5");
        check_room(rig, "null", true);

        sender->send("temperature", "21");  // 16 K more, at once
        check_room(rig, "21", false);
        sender->hand_out_kept("temperature", "5");
        check_room(rig, "21", false);
    });
}

TEST_CASE("an outside temperature that the broker had kept counts only while none has come, also none by HTTP") {
    for (const bool has_come_by_http : {false, true}) {
        CAPTURE(has_come_by_http);
        BrokerRig::run({{"OutTempSrc", std::uint8_t{2}}}, 200'000, [&](BrokerRig& rig) {
            const auto sender = std::make_unique<Sender>(rig);
            rig.work_for(5'000);
            if (has_come_by_http) {
                const auto result = rig.unit.room.sensors().pushed_outside().push(ot3::board::now_ms(), 7.5F);
                CHECK(result == ot3::control::PushResult::Taken);
            }
            sender->hand_out_kept("outside_temperature", "-20");
            rig.work_for(kStatePeriodMs + 1'000);
            CHECK(tells(rig, has_come_by_http ? "\"OutsideTemp\":7.5" : "\"OutsideTemp\":-20"));
            sender->send("outside_temperature", "3.5");
            rig.work_for(kStatePeriodMs + 1'000);
            CHECK(tells(rig, "\"OutsideTemp\":3.5"));
        });
    }
}

TEST_CASE("a login with a kept message for every command changes no setting and leaves a boost running") {
    struct Row {
        std::string_view command;
        std::string_view payload;
    };
    constexpr std::array kKept = {
        Row{"mode", "off"},
        Row{"mode_manual", "heat"},
        Row{"targetTemperature", "9.5"},
        Row{"targetTemperature_manual", "33"},
        Row{"DHWMode", "off"},
        Row{"DHWSetpoint", "37"},
        Row{"chmax", "41"},
        Row{"max_modulation", "13"},
        Row{"tempSource", "MQTT"},
        Row{"schedule", R"({"skd_en":true,"skd":{"mo":[]}})"},
        Row{"config", R"({"roomSpMin":8,"webAuthPass":"abc"})"},
        Row{"btnDisplayOff", "PRESS"},
        Row{"boost", "off"},
        Row{"preset", "none"},
        Row{"hold", R"({"mode":"off"})"},
    };
    BrokerRig::run({}, 200'000, [&](BrokerRig& rig) {
        const auto sender = std::make_unique<Sender>(rig);
        rig.work_for(5'000);
        sender->send("mode", "heat");
        sender->send("boost", "on");
        rig.work_for(kStatePeriodMs + 1'000);
        REQUIRE(tells(rig, "\"holdMode\":\"boost\""));
        const std::uint32_t revision = rig.unit.values.revision();
        for (int login = 0; login < 2; ++login) {
            for (const Row& row : kKept) {
                sender->hand_out_kept(row.command, row.payload);
            }
            rig.work_for(kStatePeriodMs + 1'000);
            CHECK(rig.unit.values.revision() == revision);
            CHECK(tells(rig, "\"holdMode\":\"boost\""));
        }
        sender->send("boost", "off");  // sent while the unit is connected
        rig.work_for(kStatePeriodMs + 1'000);
        CHECK_FALSE(tells(rig, "\"holdMode\":\"boost\""));
    });
}
