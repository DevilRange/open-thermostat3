// F09: boost, away and vacation from Home Assistant, up to the order for the schedule.
#include "ot3/mqtt_hold.h"

#include <doctest/doctest.h>

#include <array>
#include <limits>
#include <string>
#include <string_view>

#include "json.h"
#include "mqtt_commands_bench.h"
#include "mqtt_fixes.h"
#include "ot3/mqtt_discovery.h"
#include "ot3/mqtt_state.h"

namespace {

using namespace ot3::mqtt;
using ot3::json::Value;
using ot3::schedule::HoldMode;
using ot3::settings::Refusal;
using ot3::test::kMqttOriginal;
using ot3::test::only;

struct Bench : ot3::test::CommandBench {
    explicit Bench(HoldMode running = HoldMode::Off) {
        fixes = only(&MqttDeviations::boost_from_mqtt);
        recipient.hold = running;
    }
};

struct Row {
    HoldMode running;
    const char* command;
    const char* payload;
};

TEST_CASE("switch and presets ask for the usual hold") {
    struct Wish {
        Row row;
        HoldMode wanted;
    };
    for (const Wish& wish : {
             Wish{{HoldMode::Off, "boost", "on"}, HoldMode::Boost},
             Wish{{HoldMode::Away, "boost", "on"}, HoldMode::Boost},
             Wish{{HoldMode::Off, "preset", " boost\n"}, HoldMode::Boost},
             Wish{{HoldMode::Off, "preset", "away"}, HoldMode::Away},
             Wish{{HoldMode::Boost, "preset", "none"}, HoldMode::Off},
             Wish{{HoldMode::Vacation, "preset", "none"}, HoldMode::Off},
             Wish{{HoldMode::Off, "hold", R"({"mode":"away"})"}, HoldMode::Away},
             Wish{{HoldMode::Away, "hold", R"({"mode":"off"})"}, HoldMode::Off},
         }) {
        INFO(wish.row.command, " ", wish.row.payload);
        Bench bench(wish.row.running);
        const Order order = bench.send(wish.row.command, wish.row.payload);
        REQUIRE(order.kind == Order::Kind::Hold);
        CHECK(order.hold.mode == wish.wanted);
        CHECK_FALSE(order.hold.temperature_c.has_value());
        CHECK(order.hold.minutes == 0);
        CHECK(order.refusal == Refusal::None);
    }
}

TEST_CASE("the preset vacation has the temperature of the page's button, not the one of a hold without a value") {
    Bench bench(HoldMode::Boost);
    const Order order = bench.send("preset", "vacation");
    REQUIRE(order.kind == Order::Kind::Hold);
    CHECK(order.hold.mode == HoldMode::Vacation);
    CHECK(order.hold.temperature_c == 10.0F);
    CHECK(order.hold.minutes == 0);
}

TEST_CASE("our command for a vacation without a temperature: 10 degrees, or frost protection if that is warmer") {
    struct Wish {
        float frost_protection_c;
        const char* payload;
        float temperature_c;
    };
    for (const Wish& wish : {
             Wish{6.0F, R"({"mode":"vacation"})", 10.0F},
             Wish{6.0F, R"({"mode":"vacation","minutes":600})", 10.0F},
             Wish{12.0F, R"({"mode":"vacation"})", 12.0F},
             Wish{12.0F, R"({"mode":"vacation","temp":7})", 7.0F},
             Wish{std::numeric_limits<float>::quiet_NaN(), R"({"mode":"vacation"})", 10.0F},
         }) {
        CAPTURE(wish.frost_protection_c);
        CAPTURE(wish.payload);
        Bench bench;
        bench.settings.set<ot3::settings::Id::FrostTemp>(wish.frost_protection_c);
        const Order order = bench.send("hold", wish.payload);
        REQUIRE(order.kind == Order::Kind::Hold);
        CHECK(order.hold.mode == HoldMode::Vacation);
        CHECK(order.hold.temperature_c == wish.temperature_c);
    }
    // The one that is running keeps its temperature.
    Bench bench(HoldMode::Vacation);
    CHECK(bench.send("hold", R"({"mode":"vacation"})").kind == Order::Kind::None);
}

TEST_CASE("what is running already stays as it is, and so does everything after an unknown text") {
    for (const Row& row : {
             Row{HoldMode::Boost, "boost", "on"},
             Row{HoldMode::Boost, "preset", "boost"},
             Row{HoldMode::Away, "preset", "away"},
             Row{HoldMode::Vacation, "preset", "vacation"},
             Row{HoldMode::Boost, "hold", R"({"mode":"boost"})"},
             Row{HoldMode::Off, "boost", "ON"},
             Row{HoldMode::Off, "boost", ""},
             Row{HoldMode::Boost, "preset", "off"},
             Row{HoldMode::Boost, "preset", "eco"},
             Row{HoldMode::Boost, "preset", ""},
         }) {
        INFO(static_cast<int>(row.running), " ", row.command, " ", row.payload);
        Bench bench(row.running);
        const Order order = bench.send(row.command, row.payload);
        CHECK(order.kind == Order::Kind::None);
        CHECK(order.refusal == Refusal::None);
    }
}

TEST_CASE("a command that ends a hold is always passed on, whatever is said to run") {
    for (const HoldMode running : {HoldMode::Off, HoldMode::Boost, HoldMode::Away, HoldMode::Vacation}) {
        INFO(static_cast<int>(running));
        Bench bench(running);
        const Order by_switch = bench.send("boost", "off");
        CHECK(by_switch.kind == Order::Kind::EndBoost);
        CHECK(by_switch.hold.mode == HoldMode::Off);
        for (const Order& order : {bench.send("preset", "none"), bench.send("hold", R"({"mode":"off"})")}) {
            CHECK(order.kind == Order::Kind::Hold);
            CHECK(order.hold.mode == HoldMode::Off);
        }
    }
}

TEST_CASE("a command with values of its own starts the hold anew") {
    Bench bench(HoldMode::Boost);
    const Order both = bench.send("hold", R"({"mode":"boost","temp":23,"minutes":45})");
    REQUIRE(both.kind == Order::Kind::Hold);
    CHECK(both.hold.mode == HoldMode::Boost);
    CHECK(both.hold.temperature_c == 23.0F);
    CHECK(both.hold.minutes == 45);
    CHECK(bench.send("hold", R"({"mode":"boost","minutes":45})").kind == Order::Kind::Hold);
    CHECK(bench.send("hold", R"({"mode":"boost","temp":23})").kind == Order::Kind::Hold);
}

TEST_CASE("a refused command tells why, and ends nothing") {
    Bench bench(HoldMode::Boost);
    for (const char* payload : {"", "boost", R"({"mode":"party"})", R"({"minutes":30})", R"({"mode":"boost")"}) {
        INFO(payload);
        const Order order = bench.send("hold", payload);
        CHECK(order.kind == Order::Kind::None);
        CHECK(order.refusal != Refusal::None);
    }
}

TEST_CASE("a message that the broker had kept starts and ends nothing") {
    for (const Row& row :
         {Row{HoldMode::Off, "boost", "on"}, Row{HoldMode::Boost, "boost", "off"},
          Row{HoldMode::Boost, "preset", "none"}, Row{HoldMode::Off, "hold", R"({"mode":"boost","minutes":45})"}}) {
        INFO(row.command);
        Bench bench(row.running);
        const Topic topic = Topics(bench.recipient.id, true).command(row.command);
        const Order order = bench.take({.topic = topic.view(), .payload = row.payload, .retained = true});
        CHECK(order.kind == Order::Kind::KeptCommand);
        const Order fresh = bench.take({.topic = topic.view(), .payload = row.payload, .retained = false});
        CHECK((fresh.kind == Order::Kind::Hold || fresh.kind == Order::Kind::EndBoost));
    }
}

TEST_CASE("without the switch the three commands are unknown, as in the original") {
    Bench bench;
    bench.fixes = kMqttOriginal;
    for (const Row& row :
         {Row{HoldMode::Off, "boost", "on"}, Row{HoldMode::Off, "preset", "away"}, Row{HoldMode::Off, "hold", "{"}}) {
        const Topic topic = Topics(bench.recipient.id, true).command(row.command);
        for (const bool retained : {false, true}) {
            const Order order = bench.take({.topic = topic.view(), .payload = row.payload, .retained = retained});
            CHECK(order.kind == Order::Kind::None);
            CHECK(order.refusal == Refusal::None);
        }
    }
}

/// What Home Assistant gets for a hold.
struct Messages {
    Value state(const HoldReport& hold) {
        live.hold = hold;
        return ot3::json::parse(std::string(*write_state(id, settings, live, false, fixes, buffer)));
    }
    Value announcement(std::size_t index) {
        const Announcer announcer(id, origin, facts_to_announce(settings, live, fixes));
        return ot3::json::parse(std::string(*announcer.message(index, buffer)));
    }
    std::string topic(std::size_t index) const {
        return std::string(Announcer(id, origin, facts_to_announce(settings, live, fixes)).topic(index).view());
    }

    DeviceId id{MacAddress{1, 2, 3, 4, 5, 6}};
    Origin origin{.name = "a", .url = "b", .version = "c"};
    ot3::settings::Settings settings;
    LiveValues live;
    MqttDeviations fixes = only(&MqttDeviations::boost_from_mqtt);
    std::array<char, 4096> buffer{};
};

TEST_CASE("the state tells what is really running") {
    Messages messages;
    const Value boost = messages.state({.mode = HoldMode::Boost, .temperature_c = 22.5F, .until_s = 1767618000});
    CHECK(boost["holdMode"].text() == "boost");
    CHECK(boost["holdSetpoint"].number() == 22.5);
    CHECK(boost["holdUntil"].number() == 1767618000);
    const Value away = messages.state({.mode = HoldMode::Away, .temperature_c = 16.0F, .until_s = 0});
    CHECK(away["holdMode"].text() == "away");
    CHECK(away["holdSetpoint"].number() == 16);
    CHECK(away["holdUntil"].type() == Value::Type::Null);
    const Value none = messages.state({.mode = HoldMode::Off, .temperature_c = 22.5F, .until_s = 1767618000});
    CHECK(none["holdMode"].text() == "off");
    CHECK(none["holdSetpoint"].type() == Value::Type::Null);
    CHECK(none["holdUntil"].type() == Value::Type::Null);
    messages.fixes = kMqttOriginal;
    const Value original = messages.state({.mode = HoldMode::Boost, .temperature_c = 22.5F, .until_s = 1767618000});
    CHECK(original.members().size() + 3 == none.members().size());
    CHECK_FALSE(original.has("holdMode"));
}

constexpr std::string_view kStateTopic = "~/stat/things/thermostat/properties";
constexpr std::string_view kCommands = "~/cmnd/things/thermostat/properties/";

TEST_CASE("the room climate gets the presets and keeps everything else") {
    Messages messages;
    const Value room = messages.announcement(0);
    REQUIRE(room["preset_modes"].size() == 3);
    CHECK(room["preset_modes"][0].text() == "boost");
    CHECK(room["preset_modes"][1].text() == "away");
    CHECK(room["preset_modes"][2].text() == "vacation");
    CHECK(room["preset_mode_command_topic"].text() == std::string(kCommands) + "preset");
    CHECK(room["preset_mode_state_topic"].text() == kStateTopic);
    CHECK(room["preset_mode_value_template"].text() ==
          "{{'none' if value_json.holdMode == 'off' else value_json.holdMode}}");
    CHECK(room["json_attributes_topic"].text() == kStateTopic);
    CHECK(room["json_attributes_template"].text() ==
          "{{ {'hold_temperature': value_json.holdSetpoint, "
          "'hold_end': value_json.holdUntil | timestamp_local(none)} | tojson }}");
    CHECK_FALSE(messages.announcement(1).has("preset_modes"));
    CHECK_FALSE(messages.announcement(2).has("preset_modes"));
    messages.fixes = kMqttOriginal;
    const Value original = messages.announcement(0);
    CHECK(original.members().size() + 6 == room.members().size());
    for (const auto& [name, value] : original.members()) {
        INFO(name);
        CHECK(room.has(name));
    }
    CHECK(original["unique_id"].text() == room["unique_id"].text());
}

TEST_CASE("the switch Boost is a new entity behind those of the original") {
    Messages messages;
    CHECK(messages.topic(kAnnouncements) == "homeassistant/switch/diyless_010203040506/boost/config");
    const Value boost = messages.announcement(kAnnouncements);
    CHECK(boost["name"].text() == "Boost");
    CHECK(boost["unique_id"].text() == "diyless_boost_010203040506");
    CHECK(boost["~"].text() == "diyless_thermostat_010203040506");
    CHECK(boost["command_topic"].text() == std::string(kCommands) + "boost");
    CHECK(boost["payload_on"].text() == "on");
    CHECK(boost["payload_off"].text() == "off");
    CHECK(boost["state_topic"].text() == kStateTopic);
    CHECK(boost["value_template"].text() == "{{'on' if value_json.holdMode == 'boost' else 'off'}}");
    CHECK(boost["avty_t"].text() == "diyless_thermostat_010203040506/avail");
    CHECK(boost["dev"]["ids"][0].text() == "diyless_010203040506");
    CHECK_FALSE(boost.has("retain"));
    CHECK_FALSE(boost.has("optimistic"));
}

}  // namespace
