#include "ot3/settings_requests.h"

#include <doctest/doctest.h>

#include <cmath>
#include <limits>
#include <string>
#include <variant>

#include "ot3/settings_checks.h"
#include "ot3/settings_config.h"
#include "settings_original.h"

namespace {

using namespace ot3::settings;
using ot3::test::all_but;
using ot3::test::kAsTheOriginal;
using ot3::test::only_one;

constexpr SettingsDeviations kFixed;
constexpr SettingsDeviations kBreakAllowed = {.broken_json_refused = false};
/// Not with the others on: they refuse infinite numbers too, because no range has room for them.
constexpr auto kOnlyFinite = only_one(&SettingsDeviations::finite_numbers_only);

struct Bench {
    ConfigOutcome config(const std::string& body, const SettingsDeviations& fixes = kFixed) {
        sent = body;  // the outcome points into it
        return save_config(settings, sent, fixes);
    }
    Settings settings;
    std::string sent;
};

TEST_CASE("the order in the request does not matter for CH min and CH max") {
    for (const char* body : {R"({"chMin":50,"chMax":40})", R"({"chMax":40,"chMin":50})"}) {
        Bench bench;
        (void)bench.config(body);
        CHECK(bench.settings.get<Id::ChMin>() == 50.0F);
        CHECK(bench.settings.get<Id::ChLimit>() == 40.0F);
        CHECK(bench.settings.get<Id::ManualSetpoint>() == 40.0F);
    }
}

TEST_CASE("in the original the manual setpoint follows CH min and CH max as they were sent") {
    constexpr SettingsDeviations kOld = all_but(&SettingsDeviations::manual_follows_real_limits);
    Bench bench;
    bench.settings.set<Id::ChLimit>(45.0F);
    (void)bench.config(R"({"chMin":60})", kOld);
    CHECK(bench.settings.get<Id::ChMin>() == 45.0F);
    CHECK(bench.settings.get<Id::ManualSetpoint>() == 60.0F);
    (void)bench.config(R"({"chMax":0})", kOld);
    CHECK(bench.settings.get<Id::ManualSetpoint>() == 0.0F);
}

TEST_CASE("CH min below 10 is none, also with a low CH max") {
    Bench bench;
    bench.settings.set<Id::ChLimit>(3.0F);
    (void)bench.config(R"({"chMin":5})");
    CHECK(bench.settings.get<Id::ChMin>() == 0.0F);
    (void)bench.config(R"({"chMin":50})");
    CHECK(bench.settings.get<Id::ChMin>() == 3.0F);
}

TEST_CASE("one field of every rule") {
    Bench bench;
    (void)bench.config(R"({"heatOnSensorFailure":true,"optStart":0,"otMqttPub":4,"legionellaDay":6,"unknown":1})");
    CHECK(bench.settings.get<Id::HeatSensFail>());
    CHECK(bench.settings.get<Id::OptStart>());
    CHECK(bench.settings.get<Id::OtMqttOut>() == 4);
    CHECK(bench.settings.get<Id::LegionellaDay>() == 6);
    (void)bench.config(R"({"roomSpMin":4.99,"roomSpMax":25.9,"roomSpStep":0.1,"sensorFaultChangeThreshold":-1})");
    CHECK(bench.settings.get<Id::RoomSpMin>() == 5);
    CHECK(bench.settings.get<Id::RoomSpMax>() == 25);
    CHECK(bench.settings.get<Id::RoomSpStep>() == 0.1F);
    CHECK(bench.settings.get<Id::OwFaultThrsh>() == 1.5F);
    (void)bench.config(R"({"intSensorOffset":-1,"extSensorOffset":0.5})");
    CHECK(bench.settings.get<Id::IntSensOffs>() == 236);
    CHECK(bench.settings.get<Id::ExtSensOffs>() == 10);
    (void)bench.config(R"({"sensorFailureSp":0.0,"mqttHaStatePeriod":0,"mqttPassword":"p"})");
    (void)bench.config(R"({"mqttPassword":"","sensorFailureSp":-1})");
    CHECK(bench.settings.get<Id::SensorFailSp>() == -1.0F);
    CHECK(bench.settings.get<Id::HaStatePeriod>() == 5);
    CHECK(bench.settings.get<Id::MqttPass>() == "p");
}

TEST_CASE("whole numbers beyond 32 bits are ignored") {
    Bench bench;
    (void)bench.config(R"({"mqttConnectionTimeout":2147483648,"tz_id":4})");
    CHECK(bench.settings.revision() == 0);
    (void)bench.config(R"({"mqttConnectionTimeout":2147483647})");
    CHECK(bench.settings.get<Id::MqttTimeout>() == 2147483647);
    (void)bench.config(R"({"mqttConnectionTimeout":-2147483649})");
    CHECK(bench.settings.get<Id::MqttTimeout>() == 2147483647);
}

TEST_CASE("a number beyond the float range is ignored") {
    const std::string config = R"({"chMin":1e39,"chMax":-1e39,"pidKp":1e39,"pidIntegral":1e39,"mqttPort":1e39})";
    const std::string backup = R"({"chMin":1e39,"pidKp":-1e39,"mqttPort":1e39,"HaStatePeriod":1e39,"otPrint":1e39})";
    Bench bench;
    for (const SettingsDeviations& fixes : {kFixed, kOnlyFinite}) {
        CHECK_FALSE(bench.config(config, fixes).integral.has_value());
        CHECK(restore_backup(bench.settings, backup, fixes).refusal == Refusal::None);
        CHECK(bench.settings.revision() == 0);
    }
}

TEST_CASE("without the fix a number beyond the float range is read as it was") {
    constexpr float kInfinite = std::numeric_limits<float>::infinity();
    Bench bench;
    (void)bench.config(R"({"chMin":1e39,"pidKp":1e39})", kAsTheOriginal);
    CHECK(bench.settings.get<Id::ChMin>() == kInfinite);
    CHECK(bench.settings.get<Id::ManualSetpoint>() == kInfinite);
    CHECK(bench.settings.get<Id::PidKp>() == 30.0F);
    (void)bench.config(R"({"chMax":-1e39})", kAsTheOriginal);
    CHECK(bench.settings.get<Id::ChLimit>() == -kInfinite);
    CHECK(restore_backup(bench.settings, R"({"pidKp":1e39,"mqttPort":1e39})", kAsTheOriginal).refusal == Refusal::None);
    CHECK(bench.settings.get<Id::PidKp>() == kInfinite);
    CHECK(bench.settings.get<Id::MqttPort>() == 1883);
}

TEST_CASE("by a backup no float gets infinite") {
    for (const char* number : {"1e39", "-1e39"}) {
        for (const Row& row : kTable) {
            if (type_of(row.id) != Type::Number) {
                continue;
            }
            const std::string body = "{\"" + std::string(row.key) + "\":" + number + "}";
            CAPTURE(body);
            Settings settings;
            CHECK(restore_backup(settings, body, kOnlyFinite).refusal == Refusal::None);
            CHECK(settings.revision() == 0);
            CHECK(restore_backup(settings, body, kAsTheOriginal).refusal == Refusal::None);
            CHECK(std::isinf(std::get<float>(settings.value(row.id))) != is_ours(row.id));
        }
    }
}

TEST_CASE("fix B42: a request that is not complete JSON changes nothing and is refused") {
    for (const char* body : {R"({"chMin":35)", R"({"chMin":35,,})", R"({"chMin":35,"mqttUser":"\q"})",
                             R"({"chMin":35,"x":tru})", "", "x"}) {
        CAPTURE(body);
        Bench bench;
        CHECK(bench.config(body).refusal == Refusal::BrokenJson);
        CHECK(restore_backup(bench.settings, body, kFixed).refusal == Refusal::BrokenJson);
        CHECK(bench.settings.revision() == 0);
    }
    Settings settings;
    CHECK(save_max_modulation(settings, R"({"maxRelModLevel":50,"loopMaxRelModLevel":true)", kFixed) ==
          Refusal::BrokenJson);
    CHECK(save_member_id(settings, R"({"memberId":5)", kFixed) == Refusal::BrokenJson);
    CHECK(save_sensor_config(settings, R"({"mode":"MQTT")", kFixed) == Refusal::BrokenJson);
    CHECK(save_schedule(settings, R"({"skd":{"mo":[]})", kFixed).refusal == Refusal::BrokenJson);
    CHECK(settings.revision() == 0);
}

TEST_CASE("without the fix what stands before the break counts, as in the original") {
    Bench bench;
    CHECK(bench.config(R"({"chMin":35,"mqttUser":"\q","pidKp":20})", kBreakAllowed).refusal == Refusal::None);
    CHECK(bench.settings.get<Id::ChMin>() == 35.0F);
    CHECK(bench.settings.get<Id::PidKp>() == 30.0F);
    CHECK(save_schedule(bench.settings, R"({"skd":{"mo":[{"t":"06:00")", kBreakAllowed).refusal == Refusal::None);
    CHECK(bench.settings.get<Id::Schedule>() == R"({"mo":[{"t":"06:00"}]})");
}

TEST_CASE("the fix for broken JSON does not refuse what the original reads to its end") {
    for (const char* body : {R"({"chMin":35} x)", "{'chMin':35}", "{chMin:35}", R"({"chMin":35}{"chMin":40})"}) {
        CAPTURE(body);
        Bench bench;
        CHECK(bench.config(body).refusal == Refusal::None);
        CHECK(bench.settings.get<Id::ChMin>() == 35.0F);
    }
    Bench bench;
    CHECK(bench.config("[1]").refusal == Refusal::None);
    CHECK(bench.settings.revision() == 0);
}

TEST_CASE("a name that comes twice: only the last value counts, also if its type is wrong") {
    Bench bench;
    (void)bench.config(R"({"chMin":35,"chMin":"x","pidKp":20,"pidKp":"x","pidKi":1,"pidKi":2})");
    CHECK(bench.settings.get<Id::ChMin>() == 0.0F);
    CHECK(bench.settings.get<Id::PidKp>() == 30.0F);
    CHECK(bench.settings.get<Id::PidKi>() == 2.0F);
    CHECK(restore_backup(bench.settings, R"({"chMin":35,"chMin":"x","pidKp":20,"pidKp":21})", kFixed).refusal ==
          Refusal::None);
    CHECK(bench.settings.get<Id::ChMin>() == 0.0F);
    CHECK(bench.settings.get<Id::PidKp>() == 21.0F);
}

TEST_CASE("integral: 0 and other types are ignored") {
    Bench bench;
    CHECK(bench.config(R"({"pidIntegral":42.5})").integral == 42.5F);
    CHECK(bench.config(R"({"pidIntegral":-3})").integral == -3.0F);
    CHECK_FALSE(bench.config(R"({"pidIntegral":0})").integral.has_value());
    CHECK_FALSE(bench.config(R"({"pidIntegral":"5"})").integral.has_value());
    CHECK_FALSE(bench.config("{}").integral.has_value());
    CHECK(bench.settings.revision() == 0);
}

TEST_CASE("the login needs a hash, stored or on its way") {
    Bench bench;
    const std::string hash(kPasswordHashLength, 'a');
    CHECK_FALSE(bench.config(R"({"webAuthEn":true})").login_waits);
    CHECK_FALSE(bench.config(R"({"webAuthEn":true,"webAuthPass":""})").new_password.has_value());
    CHECK_FALSE(bench.config(R"({"webAuthEn":true,"webAuthPass":5})").new_password.has_value());
    CHECK(bench.settings.revision() == 0);
    const ConfigOutcome outcome = bench.config(R"({"webAuthEn":true,"webAuthPass":"x"})");
    CHECK(outcome.new_password->raw == "x");
    CHECK(outcome.login_waits);
    CHECK_FALSE(bench.settings.get<Id::WebAuthEn>());
    CHECK_FALSE(store_password_hash(bench.settings, outcome, hash.substr(1)));
    CHECK_FALSE(store_password_hash(bench.settings, outcome, hash + "a"));
    CHECK(bench.settings.revision() == 0);
    CHECK(store_password_hash(bench.settings, outcome, hash));
    CHECK(bench.settings.get<Id::WebAuthEn>());
    CHECK(bench.settings.get<Id::WebAuthHash>() == hash);
    (void)bench.config(R"({"webAuthEn":false})");
    CHECK_FALSE(bench.settings.get<Id::WebAuthEn>());
    CHECK_FALSE(bench.config(R"({"webAuthEn":true})").login_waits);
    CHECK(bench.settings.get<Id::WebAuthEn>());
}

TEST_CASE("a new password alone does not switch the login on") {
    Bench bench;
    const ConfigOutcome outcome = bench.config(R"({"webAuthPass":"x"})");
    CHECK(store_password_hash(bench.settings, outcome, std::string(kPasswordHashLength, 'a')));
    CHECK_FALSE(bench.settings.get<Id::WebAuthEn>());
}

TEST_CASE("a password that cannot be read or is empty counts as not sent, the login stays off") {
    for (const char* password : {R"(\q)", R"(\u12g4)", R"(\ud83d)", ""}) {
        for (const std::string& body : {R"({"webAuthEn":true,"webAuthPass":")" + std::string(password) + R"("})",
                                        R"({"webAuthPass":")" + std::string(password) + R"(","webAuthEn":true})"}) {
            CAPTURE(body);
            Bench bench;
            const ConfigOutcome outcome = bench.config(body, kBreakAllowed);
            CHECK_FALSE(outcome.new_password.has_value());
            CHECK_FALSE(outcome.login_waits);
            CHECK_FALSE(bench.settings.get<Id::WebAuthEn>());
        }
    }
}

TEST_CASE("texts: escapes are resolved, broken and too long ones ignored") {
    Bench bench;
    (void)bench.config(R"({"mqttUser":"J\u00f6rg","mqttAddress":"\q"})", kBreakAllowed);
    CHECK(bench.settings.get<Id::MqttUser>() == "J\u00f6rg");
    CHECK(bench.settings.get<Id::MqttIp>().empty());
    (void)bench.config(R"({"mqttUser":")" + std::string(TextPool::kCapacity, 'x') + R"("})");
    CHECK(bench.settings.get<Id::MqttUser>() == "J\u00f6rg");
}

TEST_CASE("modulation and member ID") {
    Settings settings;
    CHECK(save_max_modulation(settings, R"({"maxRelModLevel":100,"loopMaxRelModLevel":true})", kFixed) ==
          Refusal::None);
    CHECK(save_max_modulation(settings, R"({"maxRelModLevel":0,"loopMaxRelModLevel":true})", kFixed) == Refusal::None);
    CHECK(settings.get<Id::ModLevel>() == 0);
    CHECK(save_max_modulation(settings, R"({"maxRelModLevel":-1,"loopMaxRelModLevel":true})", kFixed) ==
          Refusal::ModulationMissing);
    CHECK(save_max_modulation(settings, R"({"maxRelModLevel":101,"loopMaxRelModLevel":true})", kFixed) ==
          Refusal::ModulationRange);
    CHECK(save_max_modulation(settings, R"({"maxRelModLevel":50})", kFixed) == Refusal::LoopFlagMissing);
    CHECK(settings.get<Id::ModLevel>() == 0);
    CHECK(save_member_id(settings, R"({"memberId":0})", kFixed) == Refusal::None);
    CHECK(settings.get<Id::MemberId>() == 0);
    CHECK(save_member_id(settings, R"({"memberId":1.0})", kFixed) == Refusal::MemberIdMissing);
}

TEST_CASE("sensor source: the address belongs to Bluetooth only") {
    Settings settings;
    CHECK(save_sensor_config(settings, R"({"mode":"External","selectedDevice":"a"})", kFixed) == Refusal::None);
    CHECK(settings.get<Id::TempSource>() == 3);
    CHECK(settings.get<Id::BleSensorAddr>().empty());
    CHECK(save_sensor_config(settings, R"({"mode":"Bluetooth","selectedDevice":"a4:c1:38:01:02:03"})", kFixed) ==
          Refusal::None);
    CHECK(settings.get<Id::TempSource>() == 2);
    CHECK(settings.get<Id::BleSensorAddr>() == "a4:c1:38:01:02:03");
    CHECK(save_sensor_config(settings, R"({"mode":"Bluetooth"})", kAsTheOriginal) == Refusal::None);
    CHECK(settings.get<Id::BleSensorAddr>() == "null");
}

TEST_CASE("sensor source: a text without room is refused") {
    Settings settings;
    const std::string address(TextPool::kCapacity, 'x');
    CHECK(save_sensor_config(settings, R"({"mode":"Bluetooth","selectedDevice":")" + address + R"("})", kFixed) ==
          Refusal::NoRoom);
    CHECK(settings.revision() == 0);
    CHECK(save_sensor_config(settings, R"({"mode":2})", kAsTheOriginal) == Refusal::None);
    CHECK(settings.revision() == 0);
}

TEST_CASE("schedule: objects lose their blanks, a text stays as it is") {
    Settings settings;
    CHECK(save_schedule(settings, R"({"skd": {"mo" : [ ]}, "skd_en":true})", kFixed).refusal == Refusal::None);
    CHECK(settings.get<Id::Schedule>() == R"({"mo":[]})");
    CHECK(settings.get<Id::ScheduleEn>());
    CHECK(save_schedule(settings, R"({"skd":"{ }"})", kFixed).refusal == Refusal::None);
    CHECK(settings.get<Id::Schedule>() == "{ }");
    CHECK(save_schedule(settings, R"({"skd":null})", kFixed).refusal == Refusal::None);
    CHECK(settings.get<Id::Schedule>() == "{ }");
    CHECK(save_schedule(settings, R"({"skd":"\q","skd_en":false})", kBreakAllowed).refusal == Refusal::None);
    CHECK(settings.get<Id::Schedule>() == "{ }");
    CHECK(settings.get<Id::ScheduleEn>());
    CHECK(save_schedule(settings, R"({"skd":{ "x" : [ 1.50, false ] }})", kFixed).refusal == Refusal::None);
    CHECK(settings.get<Id::Schedule>() == R"({"x":[1.5,false]})");
    CHECK(save_schedule(settings, R"({"skd":")" + std::string(TextPool::kCapacity, 'x') + R"(","tz_id":1,"tz":"UTC0"})",
                        kFixed)
              .refusal == Refusal::NoRoom);
    CHECK(settings.get<Id::TzId>() == 353);
}

TEST_CASE("time zone: number and rule only together and of the right type") {
    Settings settings;
    (void)save_schedule(settings, R"({"tz_id":"1","tz":"UTC0"})", kFixed);
    (void)save_schedule(settings, R"({"tz_id":1,"tz":5})", kFixed);
    (void)save_schedule(settings, R"({"tz_id":4294967296,"tz":"UTC0"})", kFixed);
    (void)save_schedule(settings, R"({"tz_id":-2147483649,"tz":"UTC0"})", kFixed);
    CHECK(settings.revision() == 0);
    (void)save_schedule(settings, R"({"tz_id":1,"tz":"UTC0"})", kFixed);
    CHECK(settings.get<Id::TzId>() == 1);
    CHECK(settings.get<Id::Tz>() == "UTC0");
}

TEST_CASE("modes: exact spelling only") {
    Settings settings;
    for (const char* mode : {"heat", "manual", "cool", "off"}) {
        CHECK(set_heating_mode(settings, mode));
        CHECK(settings.get<Id::ChMode>() == mode);
    }
    CHECK_FALSE(set_heating_mode(settings, "Heat"));
    CHECK_FALSE(set_heating_mode(settings, ""));
    CHECK(set_hot_water_mode(settings, "off"));
    CHECK(settings.get<Id::DhwMode>() == "off");
    CHECK(set_hot_water_mode(settings, "water"));
    CHECK_FALSE(set_hot_water_mode(settings, "heat"));
    CHECK(settings.get<Id::DhwMode>() == "water");
}

TEST_CASE("every refusal has a text") {
    CHECK(text_of(Refusal::None) == "OK");
    CHECK(text_of(Refusal::BrokenJson) == "The body is not complete JSON");
    CHECK(text_of(Refusal::NoRoom) == "no room for this text");
    CHECK(text_of(Refusal::ModulationMissing).find("maxRelModLevel") != std::string_view::npos);
    CHECK(text_of(Refusal::LoopFlagMissing).find("loopMaxRelModLevel") != std::string_view::npos);
    CHECK(text_of(Refusal::ModulationRange).find("[0..100]") != std::string_view::npos);
    CHECK(text_of(Refusal::MemberIdMissing).find("memberId") != std::string_view::npos);
}

}  // namespace
