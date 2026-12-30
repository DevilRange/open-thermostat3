#include <doctest/doctest.h>

#include <array>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

#include "ot3/hold.h"
#include "ot3/json_reader.h"
#include "ot3/json_writer.h"
#include "ot3/settings_config.h"
#include "ot3/settings_requests.h"
#include "settings_original.h"

/// B42: what counts as broken JSON, for each kind of message (spec 03c, 4.1).
namespace {

using namespace ot3::settings;
using ot3::JsonBody;
using ot3::JsonReading;
using ot3::test::all_but;
using Type = ot3::JsonValue::Type;

constexpr SettingsDeviations kFixed;

bool is_taken(std::string_view text, JsonReading reading) {
    return !ot3::json_break({text, reading}).has_value();
}

std::string compact(std::string_view text) {
    std::array<char, 64> target{};
    const ot3::JsonValue value = ot3::JsonCursor(text, JsonReading::MissingValuesAllowed).value();
    const auto length = ot3::write_compact(value, target, JsonReading::MissingValuesAllowed);
    return {target.data(), length.value_or(0)};
}

TEST_CASE("slips that are taken in every message, but not in the original") {
    for (const char* text : {R"({"a":1,})", R"({"a":[1,2,],})", R"([1 , ])", R"([[],])", R"({"a":{"b":1 , } })",
                             R"({"a":True})", R"({"a":False,"b":[None]})", "None"}) {
        CAPTURE(text);
        CHECK_FALSE(is_taken(text, JsonReading::AsTheOriginal));
        CHECK(is_taken(text, JsonReading::SlipsAllowed));
        CHECK(is_taken(text, JsonReading::MissingValuesAllowed));
    }
}

TEST_CASE("words for a missing value, only for a member of the outer object and only where they are allowed") {
    for (const char* text :
         {R"({"a":unavailable})", R"({"a":Unknown,"b":1})", R"({"a": NONE })", R"({"a":nan,})", R"({"a":NaN})",
          R"({"a":})", R"({"a": , "b":1})", R"({"b":{"c":1},"a":unknown})", R"({"a":none,"b":})"}) {
        CAPTURE(text);
        CHECK_FALSE(is_taken(text, JsonReading::AsTheOriginal));
        CHECK_FALSE(is_taken(text, JsonReading::SlipsAllowed));
        CHECK(is_taken(text, JsonReading::MissingValuesAllowed));
        const JsonBody body{text, JsonReading::MissingValuesAllowed};
        CHECK(ot3::find_member(body, "a").type == Type::Null);
        CHECK(ot3::whole_of(ot3::find_member(body, "b")).value_or(1) == 1);
    }
}

TEST_CASE("what stays broken in every message") {
    for (const char* text : {"",
                             "{",
                             R"({"a":1)",
                             R"({"a":)",
                             R"({"a":unknown)",
                             R"({,})",
                             R"({,"a":1})",
                             R"({"a":1,,})",
                             R"({"a":1,,"b":2})",
                             "[,]",
                             "[1,,]",
                             "[1,,2]",
                             "[unknown]",
                             "unknown",
                             R"({"a":{"b":unknown}})",
                             R"({"a":{"b":}})",
                             R"({"a":[nan]})",
                             R"({"a":[1,]]})",
                             R"({"a":unknown x})",
                             R"({"a":unknown1})",
                             R"({"a":unavailabl})",
                             R"({"a":21.5 °C})",
                             R"({"a":21,5})",
                             R"({"a":inf})",
                             R"({"a":on})",
                             R"({"a":TRUE})",
                             R"({"a":Tru})",
                             R"({"a":1,/**/})",
                             "\xEF\xBB\xBF{}"}) {
        CAPTURE(text);
        CHECK_FALSE(is_taken(text, JsonReading::SlipsAllowed));
        CHECK_FALSE(is_taken(text, JsonReading::MissingValuesAllowed));
    }
    const std::string deepest(ot3::JsonCursor::kDeepest + 1, '[');
    CHECK_FALSE(is_taken(deepest + std::string(deepest.size(), ']'), JsonReading::MissingValuesAllowed));
}

TEST_CASE("the first byte that does not fit") {
    struct Case {
        std::string_view text;
        std::size_t byte;
    };
    for (const Case& run : {
             Case{"", 1},
             Case{"x", 1},
             Case{R"({"roomTemp":2)", 14},
             Case{R"({"roomTemp":21,5})", 17},
             Case{R"({"a":tru})", 9},
             Case{R"({"a": x})", 7},
             Case{R"({"a":5C})", 7},
             Case{R"({"a":1.2.3})", 6},
             Case{R"({"a":"\q"})", 6},
             Case{R"({"a":1,,"b":2})", 8},
             Case{R"({"a":[1,{"b":x}]})", 14},
             Case{R"({"a" 1})", 6},
             Case{R"([[[[[[[[[[[1]]]]]]]]]]])", 12},
         }) {
        CAPTURE(run.text);
        CHECK(ot3::json_break({run.text, JsonReading::SlipsAllowed}) == run.byte);
    }
    CHECK_FALSE(ot3::json_break({"{} x", JsonReading::AsTheOriginal}).has_value());
}

TEST_CASE("slips are not written") {
    CHECK(compact(R"({'mo':[{"t":'7:00',"v":True,},],"tu":[None , ],})") ==
          R"({"mo":[{"t":"7:00","v":true}],"tu":[null]})");
    CHECK(compact("[[],[1,],]") == "[[],[1]]");
    CHECK(compact(R"({"a":1,"a":False,})") == R"({"a":false})");
}

TEST_CASE("settings: a missing value skips its member, the others count") {
    for (const char* body :
         {R"({"chMin":unavailable,"pidKp":21})", R"({"pidKp":21,"chMin":None})", R"({"chMin":,"pidKp":21,})",
          R"({"mqttUser":unknown,"roomSpMin":nan,"pidKp":21,"webAuthPass":none,"webAuthEn":,"pidIntegral":NaN})"}) {
        CAPTURE(body);
        Settings settings;
        const ConfigOutcome outcome = save_config(settings, body, kFixed);
        CHECK(outcome.refusal == Refusal::None);
        CHECK_FALSE(outcome.new_password.has_value());
        CHECK_FALSE(outcome.integral.has_value());
        CHECK(settings.get<Id::PidKp>() == 21.0F);
        CHECK(settings.unsaved().count() == 1);
    }
}

/// Every field of /save-config.
constexpr const char* kAllFields =
    "heatingAlgorithm pidKp pidKi hysteresisTop hysteresisBot curveOffset curveSlope "
    "heatOnSensorFailure sensorFailureSp roomSpStep roomSpMin roomSpMax applType flowAtDesign "
    "emitExp trimAuth kpBase minBurnSec minOffSec maxCyclesH dmRelease rampLimit openWindowEn boostDelta "
    "boostMinutes pidFloor sensorFallback exhaustOther burnerProt bpRest bpLimit "
    "condTarget heatLimitD quickSetback frostProt frostTemp outFilterH bldTimeConstH emitterCap "
    "boilerFloor pwmLowLoad adaptCurve optStart maxPreheatMin legionellaEn legionellaDay "
    "intSensorOffset extSensorOffset sensorFaultChangeThreshold sensorFaultCountIgnore outsideSource "
    "useFeelsLikeTemp locationLat locationLng weatherApiKey openWeatherMapApiKey sntpServer1 "
    "sntpServer2 sntpServer3 mqttAddress mqttPort mqttUser mqttPassword mqttUseTls "
    "mqttUseUniqueTopics mqttConnectionTimeout mqttHaStatePeriod otMqttPub dispActBrightness "
    "dispDimBrightness dispDimTimeout dispOffTimeout otSerialOut telemetryEn remoteBrokerUri "
    "remoteUser remotePassword remoteTopicPrefix chMin chMax pidIntegral webAuthPass webAuthEn";

TEST_CASE("B157: a value of the wrong type is named, for every key") {
    std::istringstream keys(kAllFields);
    std::string all = "{";
    std::size_t count = 0;
    for (std::string key; keys >> key; ++count) {
        CAPTURE(key);
        Settings settings;
        const ConfigOutcome outcome = save_config(settings, "{\"" + key + "\":[]}", kFixed);
        CHECK(outcome.refusal == Refusal::None);
        REQUIRE(outcome.not_taken.names().size() == 1);
        CHECK(key == outcome.not_taken.names().front());
        CHECK(outcome.not_taken.others() == 0);
        CHECK(settings.revision() == 0);
        all += "\"" + key + "\":[],";
    }
    Settings settings;
    const ConfigOutcome outcome = save_config(settings, all + "\"unknownField\":[]}", kFixed);
    CHECK(outcome.not_taken.names().size() == 5);
    CHECK(outcome.not_taken.others() == count - 5);
    CHECK(settings.revision() == 0);
}

TEST_CASE("null means not given for every key") {
    std::istringstream keys(kAllFields);
    std::string all = "{";
    for (std::string key; keys >> key;) {
        CAPTURE(key);
        for (const char* missing : {"null", "None", "unknown", ""}) {
            Settings settings;
            const ConfigOutcome outcome = save_config(settings, "{\"" + key + "\":" + missing + "}", kFixed);
            CHECK(outcome.refusal == Refusal::None);
            CHECK_FALSE(outcome.integral.has_value());
            CHECK_FALSE(outcome.new_password.has_value());
            CHECK(outcome.not_taken.names().empty());
            CHECK(settings.revision() == 0);
        }
        all += key + ":,";
    }
    Settings settings;
    CHECK(save_config(settings, all + "pidKp:21}", kFixed).refusal == Refusal::None);
    CHECK(settings.unsaved().count() == 1);
    for (const Row& row : kTable) {
        CHECK(restore_backup(settings, "{" + std::string(row.key) + ":null}", kFixed).skipped.none());
    }
    CHECK(settings.unsaved().count() == 1);
}

TEST_CASE("requests whose members belong together take the slips, but no missing value") {
    const auto both = [](const auto& request, const std::string& slip, const std::string& missing) {
        Settings settings;
        CHECK(request(settings, missing, kFixed) == Refusal::BrokenJson);
        CHECK(settings.revision() == 0);
        CHECK(request(settings, slip, all_but(&SettingsDeviations::broken_json_refused)) != Refusal::BrokenJson);
        CHECK(request(settings, slip, kFixed) == Refusal::None);
        CHECK(settings.revision() != 0);
    };
    both(save_max_modulation, R"({"maxRelModLevel":50,"loopMaxRelModLevel":True,})",
         R"({"maxRelModLevel":50,"loopMaxRelModLevel":True,"x":unknown})");
    both(save_member_id, R"({"memberId":5,})", R"({"memberId":unknown})");
    both(save_sensor_config, R"({"mode":"MQTT","selectedDevice":None,})", R"({"mode":"MQTT","selectedDevice":})");
    const auto schedule_request = [](Settings& settings, const std::string& body, const SettingsDeviations& fixes) {
        return save_schedule(settings, body, fixes).refusal;
    };
    both(schedule_request, R"({"skd":{"mo":[{"t":"7:00","v":20},]},"skd_en":True})", R"({"skd":unavailable})");
    Settings settings;
    CHECK(restore_backup(settings, R"({"pidKp":unknown})", kFixed).refusal == Refusal::BrokenJson);
    CHECK(restore_backup(settings, R"({"pidKp":21,"mqttEn":None,})", kFixed).refusal == Refusal::None);
    CHECK(settings.get<Id::PidKp>() == 21.0F);
}

TEST_CASE("a hold is not started from a broken request") {
    using ot3::schedule::read_hold_request;
    using ot3::schedule::ScheduleDeviations;
    for (const char* body :
         {R"({"mode":"boost","minutes":unknown})", R"({"mode":"away","temp":})", R"({"mode":"away","temp":2)"}) {
        CAPTURE(body);
        CHECK(read_hold_request(body, {}).refusal == Refusal::BrokenJson);
        CHECK(read_hold_request(body, all_but(&ScheduleDeviations::broken_json_refused)).refusal == Refusal::None);
    }
    const ot3::schedule::SentHold slip = read_hold_request(R"({"mode":"boost","temp":None,"minutes":30,})", {});
    CHECK(slip.refusal == Refusal::None);
    CHECK(slip.request.minutes == 30);
}

}  // namespace
