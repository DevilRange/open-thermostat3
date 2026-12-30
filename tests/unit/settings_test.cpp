#include "ot3/settings.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>

#include "ot3/settings_backup.h"
#include "ot3/settings_requests.h"
#include "ot3/settings_watch.h"

namespace {

using namespace ot3::settings;

TEST_CASE("a new object holds the defaults and has nothing to save") {
    const Settings settings;
    CHECK(settings.get<Id::PidKp>() == 30.0F);
    CHECK(settings.get<Id::MqttPort>() == 1883);
    CHECK(settings.get<Id::RoomSpMax>() == 30);
    CHECK(settings.get<Id::OptStart>());
    CHECK(settings.get<Id::Tz>() == "CET-1CEST,M3.5.0,M10.5.0/3");
    CHECK(settings.revision() == 0);
    CHECK(settings.unsaved().none());
}

TEST_CASE("only a different value is a change") {
    Settings settings;
    settings.set<Id::PidKp>(30.0F);
    settings.set<Id::ScheduleEn>(false);
    CHECK(settings.set(Id::ChMode, "off"));
    CHECK(settings.revision() == 0);
    settings.set<Id::PidKp>(20.0F);
    CHECK(settings.revision() == 1);
    CHECK(settings.changed_since(Id::PidKp, 0));
    CHECK_FALSE(settings.changed_since(Id::PidKp, 1));
    CHECK_FALSE(settings.changed_since(Id::PidKi, 0));
    CHECK(settings.unsaved().count() == 1);
    CHECK(settings.unsaved()[index_of(Id::PidKp)]);
}

TEST_CASE("floats closer than 0.000001 are equal") {
    Settings settings;
    settings.set<Id::PidKi>(0.0100009F);
    CHECK(settings.get<Id::PidKi>() == 0.01F);
    settings.set<Id::PidKi>(0.0100011F);
    CHECK(settings.get<Id::PidKi>() == 0.0100011F);
    settings.set<Id::PidKi>(std::numeric_limits<float>::quiet_NaN());
    CHECK(std::isnan(settings.get<Id::PidKi>()));
    settings.set<Id::PidKi>(0.01F);
    CHECK(settings.get<Id::PidKi>() == 0.01F);
}

TEST_CASE("a value of the wrong type is refused") {
    Settings settings;
    CHECK_FALSE(settings.set(Id::ChMin, 35));
    CHECK_FALSE(settings.set(Id::ChMin, "35"));
    CHECK_FALSE(settings.set(Id::ChMode, 1.0F));
    CHECK_FALSE(settings.set(Id::HaStatePeriod, 5));
    CHECK(settings.revision() == 0);
}

TEST_CASE("texts of any length stand side by side") {
    Settings settings;
    const std::string schedule(3999, 's');
    const std::string token(1500, 't');
    REQUIRE(settings.set(Id::MqttUser, "user"));
    REQUIRE(settings.set(Id::Schedule, std::string_view(schedule)));
    REQUIRE(settings.set(Id::RemoteJwt, std::string_view(token)));
    REQUIRE(settings.set(Id::MqttPass, "a longer password"));
    REQUIRE(settings.set(Id::MqttUser, ""));
    REQUIRE(settings.set(Id::Tz, "UTC0"));
    CHECK(settings.get<Id::Schedule>() == schedule);
    CHECK(settings.get<Id::RemoteJwt>() == token);
    CHECK(settings.get<Id::MqttPass>() == "a longer password");
    CHECK(settings.get<Id::MqttUser>().empty());
    CHECK(settings.get<Id::Tz>() == "UTC0");
    CHECK(settings.get<Id::ChMode>() == "off");
    CHECK(settings.get<Id::DhwMode>() == "water");
    REQUIRE(settings.set(Id::Schedule, "{}"));
    CHECK(settings.get<Id::Schedule>() == "{}");
    CHECK(settings.get<Id::RemoteJwt>() == token);
}

TEST_CASE("a text without room is refused and changes nothing") {
    Settings settings;
    const std::string half(TextPool::kCapacity / 2, 'x');
    REQUIRE(settings.set(Id::RemoteJwt, std::string_view(half)));
    const std::uint32_t before = settings.revision();
    CHECK_FALSE(settings.set(Id::RemoteUser, std::string_view(half)));
    CHECK(settings.revision() == before);
    CHECK(settings.get<Id::RemoteUser>().empty());
    CHECK(settings.get<Id::RemoteJwt>() == half);
    CHECK(settings.set(Id::RemoteUser, std::string_view(half).substr(100)));
}

TEST_CASE("everything the flash storage of the original can hold fits, one text after the other") {
    Settings settings;
    constexpr std::size_t kNvsBytes = 16128;
    std::size_t rest = kNvsBytes;
    for (const Row& row : kTable) {
        if (type_of(row.id) == Type::Text) {
            const std::string text(std::min<std::size_t>(rest, 3999), 'x');
            CHECK(settings.load(row.id, std::string_view(text)));
            rest -= text.size();
        }
    }
    CHECK(rest == 0);
}

TEST_CASE("loading keeps the exact value and is no change") {
    Settings settings;
    CHECK(settings.load(Id::PidKi, 0.0100005F));
    CHECK(settings.get<Id::PidKi>() == 0.0100005F);
    CHECK(settings.revision() == 0);
    CHECK_FALSE(settings.load(Id::PidKi, true));
}

TEST_CASE("reset: every setting gets its default and is saved") {
    Settings settings;
    settings.set<Id::LearnM0>(55.0F);
    REQUIRE(settings.set(Id::WebAuthHash, "abc"));
    settings.mark_saved(Id::LearnM0);
    reset_to_defaults(settings);
    CHECK(settings.get<Id::LearnM0>() == 30.0F);
    CHECK(settings.get<Id::WebAuthHash>().empty());
    CHECK(settings.unsaved()[index_of(Id::LearnM0)]);
    CHECK_FALSE(settings.unsaved()[index_of(Id::PidKp)]);
}

TEST_CASE("keys") {
    CHECK(find_key("chMin") == Id::ChMin);
    CHECK(find_key("capKey") == Id::CapKey);
    CHECK_FALSE(find_key("chmin").has_value());
    // The storage takes keys of up to 15 characters.
    CHECK(std::ranges::all_of(kTable, [](const Row& row) { return !row.key.empty() && row.key.size() <= 15; }));
}

TEST_CASE("notices: nothing changed, something, and once only") {
    Settings settings;
    Watch watch(settings);
    CHECK_FALSE(watch.pass(settings).any);
    settings.set<Id::PidKp>(20.0F);
    const Notice notice = watch.pass(settings);
    CHECK(notice.any);
    CHECK_FALSE(notice.mqtt_access);
    CHECK_FALSE(notice.mqtt_topics);
    CHECK_FALSE(notice.time_service);
    CHECK_FALSE(notice.design_flow);
    CHECK_FALSE(watch.pass(settings).any);
}

TEST_CASE("notices: which settings have special effects") {
    Settings settings;
    Watch watch(settings);
    for (const Row& row : kTable) {
        CAPTURE(row.key);
        const bool access = row.key == "mqttIp" || row.key == "mqttPort" || row.key == "mqttUseTls" ||
                            row.key == "mqttUser" || row.key == "mqttPass";
        const bool time = row.key == "sntpSrv1" || row.key == "sntpSrv2" || row.key == "sntpSrv3" || row.key == "tz";
        switch (type_of(row.id)) {
            case Type::Flag:
                REQUIRE(settings.set(row.id, !std::get<bool>(row.standard)));
                break;
            case Type::Byte:
                REQUIRE(settings.set(row.id, std::uint8_t{77}));
                break;
            case Type::Whole:
                REQUIRE(settings.set(row.id, 77));
                break;
            case Type::Number:
                REQUIRE(settings.set(row.id, 77.0F));
                break;
            case Type::Text:
                REQUIRE(settings.set(row.id, "77"));
                break;
        }
        const Notice notice = watch.pass(settings);
        CHECK(notice.any);
        CHECK(notice.mqtt_access == access);
        CHECK(notice.mqtt_topics == (row.key == "mqttIdTopics"));
        CHECK(notice.time_service == time);
        CHECK(notice.design_flow == (row.key == "flowAtDesign"));
        (void)watch.pass(settings);  // the cleared curve is a change of its own
    }
}

TEST_CASE("notices: the learned curve is forgotten if the design flow moves by more than 0.01") {
    Settings settings;
    settings.set<Id::LearnFad>(50.0F);
    Watch watch(settings);
    settings.set<Id::FlowAtDesign>(55.009F);
    CHECK_FALSE(watch.pass(settings).design_flow);
    CHECK(settings.get<Id::LearnFad>() == 50.0F);
    settings.set<Id::FlowAtDesign>(45.0F);
    CHECK(watch.pass(settings).design_flow);
    CHECK(settings.get<Id::LearnFad>() == 0.0F);
    CHECK(watch.pass(settings).any);
    CHECK_FALSE(watch.pass(settings).any);
    settings.set<Id::FlowAtDesign>(45.02F);
    CHECK(watch.pass(settings).design_flow);
}

TEST_CASE("notices: a learned curve that comes together with another design flow stays (B185, decision 78)") {
    Settings settings;
    settings.set<Id::LearnFad>(50.0F);
    Watch watch(settings);
    settings.set<Id::FlowAtDesign>(60.0F);
    settings.set<Id::LearnFad>(63.0F);
    const Notice notice = watch.pass(settings, true);
    CHECK(notice.any);
    CHECK_FALSE(notice.design_flow);
    CHECK_FALSE(watch.pass(settings).any);
    CHECK(settings.get<Id::LearnFad>() == 63.0F);
    settings.set<Id::FlowAtDesign>(55.0F);  // back to the first one: counted from 60 now
    CHECK(watch.pass(settings).design_flow);
    CHECK(settings.get<Id::LearnFad>() == 0.0F);
}

TEST_CASE("notices: small steps of the design flow add up until the learned curve is forgotten") {
    Settings settings;
    settings.set<Id::LearnFad>(50.0F);
    Watch watch(settings);
    settings.set<Id::FlowAtDesign>(55.009F);
    CHECK_FALSE(watch.pass(settings).design_flow);
    settings.set<Id::FlowAtDesign>(55.018F);
    CHECK(watch.pass(settings).design_flow);
    CHECK(settings.get<Id::LearnFad>() == 0.0F);
    settings.set<Id::FlowAtDesign>(55.009F);
    CHECK_FALSE(watch.pass(settings).design_flow);  // counted from 55.018 now
}

struct LimitedSink final : TextSink {
    explicit LimitedSink(std::size_t limit) : left(limit) {}
    bool put(std::string_view piece) override {
        if (left == 0) {
            return false;
        }
        --left;
        text += piece;
        return true;
    }
    std::size_t left;
    std::string text;
};

TEST_CASE("a float comes back from a backup as it was: in the original this one gets one bit more") {
    Settings settings;
    settings.set<Id::ManualSetpoint>(0x1.68ccccp5F);
    LimitedSink sink(100000);
    REQUIRE(write_backup(settings, sink));
    CHECK(sink.text.find("\"manualSetpoint\": 4.509999847e1,") != std::string::npos);
    settings.set<Id::ManualSetpoint>(45.1F);
    REQUIRE(restore_backup(settings, sink.text, {}).refusal == Refusal::None);
    CHECK(settings.get<Id::ManualSetpoint>() == 0x1.68ccccp5F);
}

TEST_CASE("backup and restore") {
    Settings settings;
    REQUIRE(settings.set(Id::MqttPass, "quote \" slash \\ line\n tab\t \x01 \u00e4"));
    REQUIRE(settings.set(Id::Schedule, R"({"mo":[{"t":"07:00","v":21.5}]})"));
    settings.set<Id::PidKi>(0.008F);
    settings.set<Id::IntSensOffs>(236);
    settings.set<Id::CapKey>(-2147483647 - 1);
    settings.set<Id::OptStart>(false);
    LimitedSink sink(100000);
    REQUIRE(write_backup(settings, sink));
    CHECK(sink.text.starts_with("{\r\n  \"sleepDisable\": false,\r\n  \"otPrint\": false,\r\n"));
    CHECK(sink.text.ends_with(
        "\r\n  \"capKey\": -2147483648,\r\n  \"openWindowEn\": true,\r\n  \"boostDelta\": 2,\r\n"
        "  \"boostMinutes\": 60,\r\n  \"pidFloor\": 0,\r\n  \"sensorFallback\": false,\r\n"
        "  \"exhaustOther\": false,\r\n  \"burnerProt\": 0,\r\n  \"bpRest\": 0,\r\n  \"bpLimit\": 0\r\n}"));
    CHECK(sink.text.find(R"("mqttPass": "quote \" slash \\ line\n tab\t )"
                         "\x01 \u00e4\"") != std::string::npos);
    Settings restored;
    REQUIRE(restore_backup(restored, sink.text, {}).refusal == Refusal::None);
    for (const Row& row : kTable) {
        CAPTURE(row.key);
        CHECK(restored.value(row.id) == settings.value(row.id));
    }
}

TEST_CASE("a refused piece ends the backup") {
    Settings settings;
    REQUIRE(settings.set(Id::ChMode, "a\"b"));
    LimitedSink complete(100000);
    REQUIRE(write_backup(settings, complete));
    const std::size_t pieces = 100000 - complete.left;
    for (std::size_t limit = 0; limit < pieces; ++limit) {
        LimitedSink sink(limit);
        CHECK_FALSE(write_backup(settings, sink));
        CHECK(complete.text.starts_with(sink.text));
    }
}

TEST_CASE("restore: values are not checked, wrong types and unknown keys are ignored") {
    Settings settings;
    (void)restore_backup(settings,
                         R"({"chMin":500,"HaStatePeriod":0,"mqttPort":"1","x":1,"mqttIp":null,"mqttUser":"\x"})",
                         {.broken_json_refused = false, .backup_checked = false});
    CHECK(settings.get<Id::ChMin>() == 500.0F);
    CHECK(settings.get<Id::HaStatePeriod>() == 0);
    CHECK(settings.unsaved().count() == 2);
}

}  // namespace
