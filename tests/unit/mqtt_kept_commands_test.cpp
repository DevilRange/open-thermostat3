// B183: commands that the broker had kept for whoever subscribes, which it hands out at every connection.
#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

#include "mqtt_commands_bench.h"
#include "ot3/mqtt_commands.h"

namespace {

using namespace ot3::mqtt;
using ot3::settings::Id;
using ot3::settings::Refusal;
using Bench = ot3::test::CommandBench;
using Kind = Order::Kind;

struct Row {
    std::string_view command;
    std::string_view payload;
    Kind when_fresh;
};
/// Every one changes something in a new thermostat, or has an order for the caller.
constexpr std::array kCommands = {
    Row{"mode", "heat", Kind::None},
    Row{"mode_manual", "heat", Kind::None},
    Row{"targetTemperature", "25", Kind::RoomSetpoint},
    Row{"targetTemperature_manual", "45", Kind::None},
    Row{"DHWMode", "off", Kind::None},
    Row{"DHWSetpoint", "47", Kind::None},
    Row{"chmax", "44", Kind::None},
    Row{"max_modulation", "33", Kind::None},
    Row{"tempSource", "MQTT", Kind::None},
    Row{"schedule", R"({"skd_en":true})", Kind::None},
    Row{"config", R"({"chMin":35,"webAuthPass":"abc"})", Kind::Config},
    Row{"config", R"({"burnerProt":3,"bpRest":45,"bpLimit":0.5})", Kind::Config},
    Row{"btnDisplayOn", "PRESS", Kind::DisplayOn},
    Row{"btnDisplayDimOn", "PRESS", Kind::DisplayDim},
    Row{"btnDisplayOff", "PRESS", Kind::DisplayOff},
};

Order send(Bench& bench, const Row& row, bool retained) {
    const Topic topic = Topics(bench.recipient.id, bench.settings.get<Id::MqttIdTopics>()).command(row.command);
    return bench.take({.topic = topic.view(), .payload = row.payload, .retained = retained});
}

/// Whether the command does what it does without the mark.
void check_acts(Bench& bench, const Row& row, bool retained) {
    const std::uint32_t revision = bench.settings.revision();
    CHECK(send(bench, row, retained).kind == row.when_fresh);
    const bool only_has_an_order = row.when_fresh != Kind::None && row.when_fresh != Kind::Config;
    CHECK((bench.settings.revision() != revision) != only_has_an_order);
}

}  // namespace

TEST_CASE("B183: a command that the broker had kept changes nothing and is reported, however often it comes") {
    for (const Row& row : kCommands) {
        INFO(row.command);
        Bench bench;
        bench.fixes.kept_commands_ignored = true;
        const std::uint32_t revision = bench.settings.revision();
        for (int connection = 0; connection < 3; ++connection) {
            const Order order = send(bench, row, true);
            CHECK(order.kind == Kind::KeptCommand);
            CHECK(order.refusal == Refusal::None);
            CHECK_FALSE(order.number_ignored);
            CHECK_FALSE(order.config.new_password.has_value());
        }
        CHECK(bench.settings.revision() == revision);
        check_acts(bench, row, false);  // sent while we are connected, it comes without the mark
    }
}

TEST_CASE("B183: the original carries out what the broker had kept") {
    for (const Row& row : kCommands) {
        INFO(row.command);
        Bench bench;
        check_acts(bench, row, true);
    }
}

TEST_CASE("B183: the integral and the temperatures are handed on, also if the broker had kept them") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        Bench bench;
        bench.fixes.kept_commands_ignored = is_fixed;
        CHECK(send(bench, {"temperature", "20.5", {}}, true).kind == Kind::RoomTemperature);
        CHECK(send(bench, {"outside_temperature", "-3", {}}, true).kind == Kind::OutsideTemperature);
        const Topic integral = Topics(bench.recipient.id, true).integral();
        CHECK(bench.take({.topic = integral.view(), .payload = "41.5", .retained = true}).kind ==
              Kind::IntegralMessage);
    }
}

TEST_CASE("B183: a kept message on a topic that is not ours is not reported") {
    Bench bench;
    bench.fixes.kept_commands_ignored = true;
    CHECK(send(bench, {"mod", "heat", {}}, true).kind == Kind::None);
}
