#include "ot3/mqtt_commands.h"

#include <doctest/doctest.h>

#include <string>
#include <string_view>
#include <utility>

#include "mqtt_commands_bench.h"
#include "ot3/storage.h"

namespace {

using namespace ot3::mqtt;
using ot3::settings::Id;
using ot3::settings::Refusal;
using Bench = ot3::test::CommandBench;

TEST_CASE("a number that is ignored is reported, for a line in the log") {
    for (const char* const command : {"temperature", "outside_temperature", "targetTemperature",
                                      "targetTemperature_manual", "DHWSetpoint", "chmax", "max_modulation"}) {
        INFO(command);
        Bench bench;
        CHECK(bench.send(command, "unknown").number_ignored);
        CHECK_FALSE(bench.send(command, "45").number_ignored);
    }
    Bench bench;
    CHECK_FALSE(bench.send("mode", "unknown").number_ignored);
}

TEST_CASE("a pushed temperature goes to the control, unchecked but only if it is a number") {
    Bench bench;
    const std::uint32_t revision = bench.settings.revision();
    const Order room = bench.send("temperature", " 21.5 ");
    CHECK(room.kind == Order::Kind::RoomTemperature);
    CHECK(room.temperature_c == 21.5F);
    const Order outside = bench.send("outside_temperature", "-300");
    CHECK(outside.kind == Order::Kind::OutsideTemperature);
    CHECK(outside.temperature_c == -300.0F);
    for (const char* text : {"", "21,5", "unavailable", "nan", "21.5C"}) {
        INFO(text);
        CHECK(bench.send("temperature", text).kind == Order::Kind::None);
        CHECK(bench.send("outside_temperature", text).kind == Order::Kind::None);
    }
    CHECK(bench.settings.revision() == revision);
}

TEST_CASE("the display buttons work with any payload") {
    Bench bench;
    CHECK(bench.send("btnDisplayOn", "PRESS").kind == Order::Kind::DisplayOn);
    CHECK(bench.send("btnDisplayDimOn", "").kind == Order::Kind::DisplayDim);
    CHECK(bench.send("btnDisplayOff", "x").kind == Order::Kind::DisplayOff);
}

TEST_CASE("the retained integral is handed on") {
    Bench bench;
    CHECK(bench.take({Topics(bench.recipient.id, true).integral().view(), "41.5", false}).kind ==
          Order::Kind::IntegralMessage);
}

TEST_CASE("the body of config goes to the settings, with what only the caller can do") {
    Bench bench;
    const Order order =
        bench.send("config", R"({"chMin":35,"pidIntegral":40.5,"webAuthPass":"abc","otLogStream":true})");
    CHECK(order.kind == Order::Kind::Config);
    CHECK(bench.settings.get<Id::ChMin>() == 35.0F);
    CHECK(order.config.integral == 40.5F);
    CHECK(order.config.new_password.has_value());
    CHECK(order.log_stream == true);
    CHECK_FALSE(bench.send("config", R"({"chMin":36})").log_stream.has_value());
}

TEST_CASE("B42: a config with broken JSON changes nothing and is reported; the original takes what stands before") {
    const std::string body = R"({"otLogStream":true,"chMin":35,"chMax":)";
    Bench bench;
    const Order refused = bench.send("config", body);
    CHECK(refused.kind == Order::Kind::None);
    CHECK(refused.refusal == Refusal::BrokenJson);
    CHECK_FALSE(refused.log_stream.has_value());
    CHECK(bench.settings.get<Id::ChMin>() == 0.0F);

    bench.settings_fixes = ot3::test::kSettingsOriginal;
    const Order taken = bench.send("config", body);
    CHECK(taken.kind == Order::Kind::Config);
    CHECK(taken.refusal == Refusal::None);
    CHECK(bench.settings.get<Id::ChMin>() == 35.0F);
}

TEST_CASE("a message for another device or of an unknown kind changes nothing") {
    Bench bench;
    const std::uint32_t revision = bench.settings.revision();
    CHECK(bench.take({"diyless_thermostat_FFFFFFFFFFFF/cmnd/things/thermostat/properties/mode", "heat", false}).kind ==
          Order::Kind::None);
    CHECK(bench.send("mod", "heat").kind == Order::Kind::None);
    CHECK(bench.settings.revision() == revision);
}

TEST_CASE("the longest message is still read, a longer one is dropped") {
    Bench bench;
    std::string payload = "heat";
    payload.resize(kLongestIncoming, ' ');
    (void)bench.send("mode", payload + " ");
    CHECK(bench.settings.get<Id::ChMode>() == "off");
    (void)bench.send("mode", payload);
    CHECK(bench.settings.get<Id::ChMode>() == "heat");
}

TEST_CASE("the mode manual of Home Assistant is a mode of the thermostat") {
    Bench bench;
    (void)bench.send("mode_manual", "heat");
    CHECK(bench.settings.get<Id::ChMode>() == "manual");
    (void)bench.send("mode_manual", "cool");
    CHECK(bench.settings.get<Id::ChMode>() == "manual");
    (void)bench.send("mode_manual", "off");
    CHECK(bench.settings.get<Id::ChMode>() == "off");
}

TEST_CASE("hot water has two names for on") {
    Bench bench;
    bench.settings.set<Id::DhwSp>(50.0F);
    for (const char* text : {"heat", "water"}) {
        (void)bench.send("DHWMode", "off");
        CHECK(bench.settings.get<Id::DhwMode>() == "off");
        (void)bench.send("DHWMode", text);
        CHECK(bench.settings.get<Id::DhwMode>() == "water");
    }
}

TEST_CASE("setpoints are rounded to what the thermostat shows") {
    Bench bench;
    (void)bench.send("targetTemperature", "20.456");
    CHECK(bench.settings.get<Id::RoomSp>() == 20.46F);
    (void)bench.send("targetTemperature_manual", "45.45");
    CHECK(bench.settings.get<Id::ManualSetpoint>() == 45.5F);
    (void)bench.send("DHWSetpoint", "45.55");
    CHECK(bench.settings.get<Id::DhwSp>() == 45.6F);
    (void)bench.send("chmax", "55.55");
    CHECK(bench.settings.get<Id::ChLimit>() == 55.6F);
}

TEST_CASE("B159: the room setpoint is only an order, so that the schedule can first do what is due") {
    Bench bench;
    const std::uint32_t revision = bench.settings.revision();
    const ot3::mqtt::Topic topic = Topics(bench.recipient.id, true).command("targetTemperature");
    const auto send = [&](std::string_view payload) { return bench.take({topic.view(), payload, false}); };
    const Order order = send("20.456");
    CHECK(order.kind == Order::Kind::RoomSetpoint);
    CHECK(order.temperature_c == 20.46F);
    CHECK(send("x").kind == Order::Kind::None);
    CHECK(bench.settings.revision() == revision);
}

TEST_CASE("text that is no number and a number that cannot be rounded leave the setpoint alone") {
    Bench bench;
    bench.settings.set<Id::RoomSp>(20.0F);
    for (const char* text : {"x", "nan", "inf", "3e38"}) {
        INFO(text);
        (void)bench.send("targetTemperature", text);
        CHECK(bench.settings.get<Id::RoomSp>() == 20.0F);
    }
}

TEST_CASE("a number ends at the first zero byte") {
    Bench bench;
    const std::string payload("20.5\0", 5);
    CHECK(bench.send("temperature", payload).temperature_c == 20.5F);
    CHECK(bench.send("outside_temperature", payload + "x").temperature_c == 20.5F);
    (void)bench.send("targetTemperature", payload);
    CHECK(bench.settings.get<Id::RoomSp>() == 20.5F);
    (void)bench.send("max_modulation", payload);
    CHECK(bench.settings.get<Id::ModLevel>() == 20);
    CHECK(bench
              .send("temperature", std::string("\0"
                                               "20",
                                               3))
              .kind == Order::Kind::None);
}

TEST_CASE("the maximum modulation is rounded to tenths, loses its fraction and is cut to 8 bits") {
    Bench bench;
    struct Row {
        const char* text;
        std::int32_t stored;
    };
    for (const Row& row :
         {Row{"50.96", 51}, Row{"17.7", 17}, Row{"88.6", 88}, Row{"17.94", 17}, Row{"17.95", 18}, Row{"29", 29},
          Row{"-0.6", 0}, Row{"-0.96", 255}, Row{"256", 0}, Row{"-1", 255}, Row{"1e30", 255}, Row{"-1e30", 0}}) {
        INFO(row.text);
        bench.settings.set<Id::ModLevel>(7);
        (void)bench.send("max_modulation", row.text);
        CHECK(bench.settings.get<Id::ModLevel>() == row.stored);
    }
    (void)bench.send("max_modulation", "x");
    CHECK(bench.settings.get<Id::ModLevel>() == 0);
}

TEST_CASE("choosing Bluetooth forgets the address of the sensor, the other sources keep it") {
    Bench bench;
    REQUIRE(bench.settings.set(Id::BleSensorAddr, std::string_view("a4:c1:38:01:02:03")));
    (void)bench.send("tempSource", "External");
    CHECK(bench.settings.get<Id::TempSource>() == 3);
    (void)bench.send("tempSource", "MQTT");
    CHECK(bench.settings.get<Id::TempSource>() == 1);
    (void)bench.send("tempSource", "BuiltIn");
    CHECK(bench.settings.get<Id::TempSource>() == 0);
    (void)bench.send("tempSource", "3");  // unlike the other sources it has no number
    CHECK(bench.settings.get<Id::TempSource>() == 0);
    CHECK(bench.settings.get<Id::BleSensorAddr>() == "a4:c1:38:01:02:03");
    (void)bench.send("tempSource", "Bluetooth");
    CHECK(bench.settings.get<Id::TempSource>() == 2);
    CHECK(bench.settings.get<Id::BleSensorAddr>().empty());
}

TEST_CASE("the source is read as a whole number") {
    Bench bench;
    for (const std::string number : {"0", "1", "2", "+1", "01", "002"}) {
        INFO(number);
        bench.settings.set<Id::TempSource>(3);
        (void)bench.send("tempSource", number);
        CHECK(bench.settings.get<Id::TempSource>() == number.back() - '0');
    }
    for (const std::string text : {"", "+", "-1", "+-1", "3", "20", "1a", "1.0", "4294967297", "+MQTT", "mqtt"}) {
        INFO(text);
        bench.settings.set<Id::TempSource>(1);
        (void)bench.send("tempSource", text);
        CHECK(bench.settings.get<Id::TempSource>() == 1);
        bench.settings.set<Id::TempSource>(0);
        (void)bench.send("tempSource", text);
        CHECK(bench.settings.get<Id::TempSource>() == 0);
    }
}

TEST_CASE("the number of the source ends at a zero byte, its name does not") {
    using namespace std::string_view_literals;
    Bench bench;
    struct Row {
        std::string_view payload;
        std::int32_t source;
    };
    for (const Row& row : {Row{"1\0"sv, 1}, Row{"2\0x"sv, 2}, Row{"+1\0002"sv, 1}, Row{"0\0\0"sv, 0}, Row{"\0001"sv, 3},
                           Row{"+\0001"sv, 3}, Row{"1x\0"sv, 3}, Row{"MQTT\0"sv, 3}}) {
        INFO(std::string(row.payload));
        bench.settings.set<Id::TempSource>(3);
        (void)bench.send("tempSource", row.payload);
        CHECK(bench.settings.get<Id::TempSource>() == row.source);
    }
}

TEST_CASE("the schedule is stored without blanks, its switch only as true or false") {
    Bench bench;
    (void)bench.send("schedule", R"({ "skd_en" : true , "skd" : { "mo" : [ ] } })");
    CHECK(bench.settings.get<Id::ScheduleEn>());
    CHECK(bench.settings.get<Id::Schedule>() == R"({"mo":[]})");
    for (const char* text : {R"({"skd_en":"false"})", R"({"skd_en":0})", R"({"skd":null})", "[]", R"({"skd_en":false)",
                             R"({"skd":{"tu":[]})", ""}) {
        INFO(text);
        (void)bench.send("schedule", text);
        CHECK(bench.settings.get<Id::ScheduleEn>());
        CHECK(bench.settings.get<Id::Schedule>() == R"({"mo":[]})");
    }
    (void)bench.send("schedule", R"({"skd_en":false})");
    CHECK_FALSE(bench.settings.get<Id::ScheduleEn>());
}

TEST_CASE("a schedule that comes as a text is stored as it is") {
    Bench bench;
    (void)bench.send("schedule", R"({"skd":"{\"mo\": [1]}"})");
    CHECK(bench.settings.get<Id::Schedule>() == R"({"mo": [1]})");
}

TEST_CASE("B123: a schedule that is no object and no text that holds one changes nothing; the original stores it") {
    struct Row {
        std::string schedule;
        std::string stored;  ///< in the original
    };
    for (const Row& row : {Row{"5", "5"}, Row{"false", "false"}, Row{"[1, 2]", "[1,2]"}, Row{R"("x")", "x"},
                           Row{R"("")", ""}, Row{R"("[]")", "[]"}, Row{R"("{\"mo\":[")", R"({"mo":[)"}}) {
        INFO(row.schedule);
        const std::string message = R"({"skd_en":true,"skd":)" + row.schedule + "}";
        Bench bench;
        REQUIRE(bench.settings.set(Id::Schedule, std::string_view(R"({"su":[]})")));
        const std::uint32_t revision = bench.settings.revision();
        const Order order = bench.send("schedule", message);
        CHECK(order.refusal == Refusal::NoSchedule);
        CHECK(order.kind == Order::Kind::None);
        CHECK(bench.settings.revision() == revision);

        bench.settings_fixes = ot3::test::kSettingsOriginal;
        CHECK(bench.send("schedule", message).refusal == Refusal::None);
        CHECK(bench.settings.get<Id::Schedule>() == row.stored);
        CHECK(bench.settings.get<Id::ScheduleEn>());
    }
}

TEST_CASE("a schedule with broken JSON changes nothing and is reported, also in the original") {
    for (const bool original : {false, true}) {
        Bench bench;
        if (original) {
            bench.settings_fixes = ot3::test::kSettingsOriginal;
        }
        const std::uint32_t revision = bench.settings.revision();
        for (const char* text : {"", "x", R"({"skd_en":true)", R"({"skd_en":true,"skd":{"mo":[}})",
                                 R"({"skd_en":true,"skd":unavailable})", R"({"skd_en":true,"skd":})"}) {
            INFO(text);
            const Order order = bench.send("schedule", text);
            CHECK(order.refusal == Refusal::BrokenJson);
            CHECK(order.kind == Order::Kind::None);
        }
        for (const char* text : {"true", "[]", "{}", R"({"skd":null})"}) {
            INFO(text);
            CHECK(bench.send("schedule", text).refusal == Refusal::None);
        }
        CHECK(bench.settings.revision() == revision);
        CHECK(bench.send("mode", "x").refusal == Refusal::None);
    }
}

TEST_CASE("B42: a last comma and the words of Python do not make a schedule broken, except in the original") {
    const std::string message = R"({"skd_en":True,"skd":{"mo":[1,],},})";
    Bench bench;
    bench.settings_fixes = ot3::test::kSettingsOriginal;
    CHECK(bench.send("schedule", message).refusal == Refusal::BrokenJson);
    CHECK_FALSE(bench.settings.get<Id::ScheduleEn>());
    bench.settings_fixes = {};
    CHECK(bench.send("schedule", message).refusal == Refusal::None);
    CHECK(bench.settings.get<Id::ScheduleEn>());
    CHECK(bench.settings.get<Id::Schedule>() == R"({"mo":[1]})");
}

TEST_CASE("the log stream is heard behind a value that is missing, except in the original") {
    const std::string message = R"({"chMin":unavailable,"chMax":,"otLogStream":true})";
    Bench bench;
    const Order order = bench.send("config", message);
    CHECK(order.kind == Order::Kind::Config);
    CHECK(order.log_stream == true);
    bench.settings_fixes = ot3::test::kSettingsOriginal;
    CHECK_FALSE(bench.send("config", message).log_stream.has_value());
}

TEST_CASE("a config that is refused for another reason does not switch the log stream either") {
    Bench bench;
    const Order order = bench.send("config", R"({"otLogStream":true,"roomSpMin":25,"roomSpMax":20})");
    CHECK(order.refusal == Refusal::RoomLimits);
    CHECK(order.kind == Order::Kind::None);
    CHECK_FALSE(order.log_stream.has_value());
}

TEST_CASE("a schedule that is too long changes nothing, also not the switch") {
    const auto message = [](std::size_t length) {
        return R"({"skd_en":true,"skd":{"mo":")" + std::string(length, 'x') + "\"}}";
    };
    Bench bench;
    const std::uint32_t revision = bench.settings.revision();
    CHECK(bench.send("schedule", message(bench.settings.text_buffer().size())).refusal == Refusal::NoRoom);
    CHECK(bench.send("schedule", message(ot3::Storage::kLongestText)).refusal == Refusal::ScheduleTooLong);
    CHECK(bench.settings.revision() == revision);
    bench.settings_fixes = ot3::test::kSettingsOriginal;  // without B22
    CHECK(bench.send("schedule", message(ot3::Storage::kLongestText)).refusal == Refusal::None);
    CHECK(bench.settings.get<Id::ScheduleEn>());
}

}  // namespace
