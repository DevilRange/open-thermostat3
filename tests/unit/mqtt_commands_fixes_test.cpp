// The fixes that act in take_message. Each test fails without its fix.
#include <doctest/doctest.h>

#include <string>
#include <string_view>
#include <utility>

#include "mqtt_commands_bench.h"
#include "ot3/mqtt_commands.h"

namespace {

using namespace ot3::mqtt;
using ot3::settings::Id;
using ot3::test::only;
using Bench = ot3::test::CommandBench;

TEST_CASE("B49: choosing Bluetooth keeps the address of the sensor, and does nothing without one") {
    for (const char* text : {"Bluetooth", "2"}) {
        Bench bench;
        bench.fixes = only(&MqttDeviations::bluetooth_address_kept);
        bench.settings.set<Id::TempSource>(1);
        (void)bench.send("tempSource", text);
        CHECK(bench.settings.get<Id::TempSource>() == 1);
        // The first one is what the original's page stores.
        for (const std::string_view no_address : {"null", "a4:c1:38:01:02", "a4:c1:38:01:02:0g"}) {
            REQUIRE(bench.settings.set(Id::BleSensorAddr, no_address));
            (void)bench.send("tempSource", text);
            CHECK(bench.settings.get<Id::TempSource>() == 1);
        }
        REQUIRE(bench.settings.set(Id::BleSensorAddr, std::string_view("a4:c1:38:01:02:03")));
        (void)bench.send("tempSource", text);
        CHECK(bench.settings.get<Id::TempSource>() == 2);
        CHECK(bench.settings.get<Id::BleSensorAddr>() == "a4:c1:38:01:02:03");
        (void)bench.send("tempSource", "BuiltIn");
        CHECK(bench.settings.get<Id::TempSource>() == 0);
    }
}

TEST_CASE("B56: a maximum modulation outside 0 to 100 is ignored") {
    Bench bench;
    bench.fixes = only(&MqttDeviations::modulation_range_checked);
    bench.settings.set<Id::ModLevel>(42);
    for (const char* text : {"-0.1", "-1", "100.1", "101", "256", "1e30"}) {
        INFO(text);
        (void)bench.send("max_modulation", text);
        CHECK(bench.settings.get<Id::ModLevel>() == 42);
    }
    (void)bench.send("max_modulation", "0");
    CHECK(bench.settings.get<Id::ModLevel>() == 0);
    (void)bench.send("max_modulation", "100");
    CHECK(bench.settings.get<Id::ModLevel>() == 100);
}

TEST_CASE("B60: setpoints are limited to the announced range, CH max is not a setpoint") {
    Bench bench;
    bench.fixes = only(&MqttDeviations::setpoints_limited);
    bench.settings.set<Id::RoomSpMin>(10);
    bench.settings.set<Id::RoomSpMax>(25);
    bench.settings.set<Id::ChMin>(35.0F);
    bench.boiler.ch_upper_c = 60;
    struct Row {
        const char* command;
        const char* payload;
        Id id;
        float stored;
    };
    for (const Row& row : {
             Row{"targetTemperature", "99", Id::RoomSp, 25.0F},
             Row{"targetTemperature", "-5", Id::RoomSp, 10.0F},
             Row{"targetTemperature", "20.456", Id::RoomSp, 20.46F},
             Row{"targetTemperature_manual", "200", Id::ManualSetpoint, 60.0F},
             Row{"targetTemperature_manual", "0", Id::ManualSetpoint, 35.0F},
             Row{"targetTemperature_manual", "45.55", Id::ManualSetpoint, 45.6F},
             Row{"DHWSetpoint", "95", Id::DhwSp, 80.0F},
             Row{"DHWSetpoint", "0", Id::DhwSp, 30.0F},
             Row{"DHWSetpoint", "48", Id::DhwSp, 48.0F},
             Row{"chmax", "200", Id::ChLimit, 200.0F},
             Row{"chmax", "0", Id::ChLimit, 0.0F},
         }) {
        INFO(row.command, " ", row.payload);
        (void)bench.send(row.command, row.payload);
        CHECK(std::get<float>(bench.settings.value(row.id)) == row.stored);
    }
}

TEST_CASE("B60: in a range that is upside down the highest value counts") {
    Bench bench;
    bench.fixes = only(&MqttDeviations::setpoints_limited);
    bench.settings.set<Id::ChMin>(60.0F);
    bench.settings.set<Id::ChLimit>(50.0F);
    (void)bench.send("targetTemperature_manual", "70");
    CHECK(bench.settings.get<Id::ManualSetpoint>() == 50.0F);
}

TEST_CASE("B60: room limits that are the wrong way round do not turn every target into the lower one") {
    for (const auto& [sent, kept] : {std::pair("21", 21.0F), std::pair("10", 18.0F), std::pair("30", 25.0F)}) {
        Bench bench;
        bench.fixes = only(&MqttDeviations::setpoints_limited);
        bench.settings.set<Id::RoomSpMin>(25);
        bench.settings.set<Id::RoomSpMax>(18);
        CHECK(bench.send("targetTemperature", sent).temperature_c == kept);
    }
}

TEST_CASE("B60: a limit that the boiler has not told does not turn every setpoint into 10") {
    Bench bench;
    bench.fixes = only(&MqttDeviations::setpoints_limited);  // without B53, which announces the range
    bench.boiler.ch_upper_c = 0;
    bench.boiler.max_ch_setpoint_c = 0;
    (void)bench.send("targetTemperature_manual", "45");
    CHECK(bench.settings.get<Id::ManualSetpoint>() == 45.0F);
    (void)bench.send("targetTemperature_manual", "99");
    CHECK(bench.settings.get<Id::ManualSetpoint>() == 80.0F);
}

TEST_CASE("commands are only heard on the topics that the setting names") {
    Bench bench;
    for (const bool with_id : {true, false}) {
        bench.settings.set<Id::MqttIdTopics>(with_id);
        const auto send = [&](bool id_in_topic, std::string_view name) {
            return bench.take({Topics(bench.recipient.id, id_in_topic).command(name).view(), "20", false}).kind;
        };
        CHECK(send(with_id, "temperature") == Order::Kind::RoomTemperature);
        CHECK(send(!with_id, "temperature") == Order::Kind::None);
    }
}

/// What a message does after a change of `mqttIdTopics` from `at_start`, on the new topic or on the old one.
struct AfterChange {
    AfterChange(bool at_start, bool all_topics_follow) : was(at_start) {
        bench.fixes.all_topics_follow = all_topics_follow;
        bench.recipient.had_id_at_start = at_start;
        bench.recipient.schedule_had_id = at_start;
        bench.settings.set<Id::MqttIdTopics>(!at_start);
    }
    Order::Kind on_new(const std::string& name) { return send(!was, name, "3").kind; }
    Order::Kind on_old(const std::string& name) { return send(was, name, "3").kind; }
    /// True if the schedule was switched on.
    bool switches_schedule(bool on_new_topic) {
        bench.settings.set<Id::ScheduleEn>(false);
        (void)send(on_new_topic != was, "schedule", R"({"skd_en":true})");
        return bench.settings.get<Id::ScheduleEn>();
    }
    /// The commands that move at once.
    void check_the_others() {
        CHECK(on_new("temperature") == Order::Kind::RoomTemperature);
        CHECK(on_new("btnDisplayOn") == Order::Kind::DisplayOn);
        CHECK(on_new("btnDisplayDimOn") == Order::Kind::DisplayDim);
        CHECK(on_new("btnDisplayOff") == Order::Kind::DisplayOff);
        for (const std::string name : {"temperature", "btnDisplayOn", "btnDisplayDimOn", "btnDisplayOff"}) {
            CHECK(on_old(name) == Order::Kind::None);
        }
    }
    Order send(bool with_id, const std::string& name, std::string_view payload) {
        return bench.take({Topics(bench.recipient.id, with_id).command(name).view(), payload, false});
    }

    Bench bench;
    bool was;
};

TEST_CASE("in the original two commands stay where they were at the start, the schedule until it runs") {
    using Kind = Order::Kind;
    for (const bool at_start : {true, false}) {
        AfterChange original(at_start, false);
        CHECK(original.on_old("outside_temperature") == Kind::OutsideTemperature);
        CHECK(original.on_new("outside_temperature") == Kind::None);
        CHECK(original.switches_schedule(false));
        CHECK_FALSE(original.switches_schedule(true));
        original.bench.recipient.schedule_had_id = !at_start;  // it ran before and after the change
        CHECK_FALSE(original.switches_schedule(false));
        CHECK(original.switches_schedule(true));
        original.check_the_others();
    }
}

TEST_CASE("B141: everything is heard on the new topics after a change of mqttIdTopics") {
    using Kind = Order::Kind;
    for (const bool at_start : {true, false}) {
        AfterChange fixed(at_start, true);
        CHECK(fixed.on_new("outside_temperature") == Kind::OutsideTemperature);
        CHECK(fixed.on_old("outside_temperature") == Kind::None);
        CHECK(fixed.switches_schedule(true));
        CHECK_FALSE(fixed.switches_schedule(false));
        fixed.check_the_others();
    }
}

}  // namespace
