#include "ot3/not_taken.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <initializer_list>
#include <string>
#include <string_view>

#include "ot3/settings_config.h"
#include "ot3/settings_requests.h"
#include "settings_original.h"

/// B157: a request says which of its values were left out (decision 53).
namespace {

using namespace ot3::settings;
using ot3::JsonValue;
using ot3::test::all_but;

constexpr SettingsDeviations kFixed;
constexpr SettingsDeviations kNotTold = all_but(&SettingsDeviations::left_out_told);
const std::string kHash(96, 'a');

bool names_are(const NotTaken& not_taken, std::initializer_list<std::string_view> names) {
    return std::ranges::equal(not_taken.names(), names, {}, [](const char* name) { return std::string_view(name); }) &&
           not_taken.others() == 0;
}

TEST_CASE("the first five fields have a name, the others are counted") {
    NotTaken not_taken;
    const JsonValue sent{JsonValue::Type::Flag, "true"};
    not_taken.note("taken", sent, true);
    not_taken.note("not given", {}, false);
    CHECK(names_are(not_taken, {}));
    for (const char* name : {"a", "b", "c", "d", "e"}) {
        not_taken.note(name, sent, false);
    }
    CHECK(names_are(not_taken, {"a", "b", "c", "d", "e"}));
    not_taken.note("f", sent, false);
    not_taken.note("g", sent, false);
    CHECK(not_taken.names().size() == 5);
    CHECK(std::string_view(not_taken.names().back()) == "e");
    CHECK(not_taken.others() == 2);
    not_taken.forget_all();
    CHECK(names_are(not_taken, {}));
}

TEST_CASE("B157: /save-config saves the rest and names what it left out") {
    Settings settings;
    const ConfigOutcome outcome = save_config(settings, R"({"pidKp":12,"chMin":"35"})", kFixed);
    CHECK(outcome.refusal == Refusal::None);
    CHECK(names_are(outcome.not_taken, {"chMin"}));
    CHECK(settings.get<Id::PidKp>() == 12.0F);
    CHECK(settings.get<Id::ChMin>() == Settings().get<Id::ChMin>());
}

TEST_CASE("B157: what cannot be taken in /save-config") {
    struct Case {
        const char* body;
        std::initializer_list<std::string_view> names;
    };
    for (const Case& run : {
             Case{R"({"roomSpMin":0,"roomSpMax":"25","roomSpStep":7})", {"roomSpStep", "roomSpMin", "roomSpMax"}},
             Case{R"({"sensorFailureSp":0,"pidIntegral":0})", {"sensorFailureSp", "pidIntegral"}},
             Case{R"({"intSensorOffset":6.4,"extSensorOffset":-6.3})", {"intSensorOffset"}},
             Case{R"({"boostMinutes":14,"pidFloor":60.5,"mqttPort":1.5})", {"pidFloor", "boostMinutes", "mqttPort"}},
             Case{R"({"webAuthPass":5,"webAuthEn":"true"})", {"webAuthPass", "webAuthEn"}},
             Case{R"({"mqttPassword":5,"chMax":true})", {"mqttPassword", "chMax"}},
             // nothing given, or taken in another form
             Case{R"({"mqttPassword":"","webAuthPass":"","chMin":5,"pidFloor":5,"noSuchField":[],"chMax":0})", {}},
         }) {
        CAPTURE(run.body);
        Settings settings;
        const ConfigOutcome outcome = save_config(settings, run.body, kFixed);
        CHECK(outcome.refusal == Refusal::None);
        CHECK(names_are(outcome.not_taken, run.names));
        Settings same;
        CHECK(names_are(save_config(same, run.body, kNotTold).not_taken, {}));
        CHECK(
            std::ranges::all_of(kTable, [&](const Row& row) { return settings.value(row.id) == same.value(row.id); }));
    }
}

TEST_CASE("B157: the login needs a password, stored or in the same request") {
    for (const bool stored : {false, true}) {
        CAPTURE(stored);
        Settings settings;
        if (stored) {
            REQUIRE(settings.set(Id::WebAuthHash, kHash));
        }
        const ConfigOutcome alone = save_config(settings, R"({"webAuthEn":true})", kFixed);
        CHECK(alone.not_taken.names().size() == (stored ? 0 : 1));
        CHECK(settings.get<Id::WebAuthEn>() == stored);
        CHECK(names_are(save_config(settings, R"({"webAuthEn":true,"webAuthPass":"x"})", kFixed).not_taken, {}));
        CHECK(names_are(save_config(settings, R"({"webAuthEn":false})", kFixed).not_taken, {}));
    }
}

TEST_CASE("B157: a refused request names nothing, because nothing was saved") {
    Settings settings;
    const ConfigOutcome outcome = save_config(settings, R"({"pidKp":"x","roomSpMin":25,"roomSpMax":20})", kFixed);
    CHECK(outcome.refusal == Refusal::RoomLimits);
    CHECK(names_are(outcome.not_taken, {}));
}

TEST_CASE("B157: /save-schedule") {
    struct Case {
        const char* body;
        std::initializer_list<std::string_view> names;
    };
    for (const Case& run : {
             Case{R"({"skd":{"mo":[]},"skd_en":true,"tz_id":1,"tz":"UTC0"})", {}},
             Case{R"({"skd":{"mo":[]},"skd_en":1})", {"skd_en"}},
             Case{R"({"skd":{"mo":[]},"tz_id":"1","tz":"UTC0"})", {"tz_id", "tz"}},
             Case{R"({"skd":{"mo":[]},"tz_id":1})", {"tz_id"}},
             Case{R"({"skd":{"mo":[]},"skd_en":null,"tz_id":null,"tz":null})", {}},
         }) {
        CAPTURE(run.body);
        Settings settings;
        const ScheduleOutcome outcome = save_schedule(settings, run.body, kFixed);
        CHECK(outcome.refusal == Refusal::None);
        CHECK(names_are(outcome.not_taken, run.names));
        CHECK(settings.get<Id::Schedule>() == R"({"mo":[]})");
        CHECK(names_are(save_schedule(settings, run.body, kNotTold).not_taken, {}));
    }
    Settings settings;
    const ScheduleOutcome refused = save_schedule(settings, R"({"skd":5,"skd_en":1})", kFixed);
    CHECK(refused.refusal == Refusal::NoSchedule);
    CHECK(names_are(refused.not_taken, {}));
}

TEST_CASE("B157: /save-sensor-config without a mode that is known is refused") {
    for (const char* body : {R"({"mode":"BuiltIn "})", R"({"mode":"mqtt"})", R"({"mode":2})", R"({"mode":null})", "{}",
                             R"({"selectedDevice":"a4:c1"})"}) {
        CAPTURE(body);
        Settings settings;
        CHECK(save_sensor_config(settings, body, kFixed) == Refusal::SensorMode);
        CHECK(save_sensor_config(settings, body, kNotTold) == Refusal::None);
        CHECK(settings.revision() == 0);
    }
    CHECK(text_of(Refusal::SensorMode) == "mode should be BuiltIn, MQTT, Bluetooth or External");
}

}  // namespace
