#include <doctest/doctest.h>

#include <cstdint>
#include <string>
#include <string_view>

#include "memory_storage.h"
#include "ot3/settings_backup.h"
#include "ot3/settings_checks.h"
#include "ot3/settings_config.h"
#include "ot3/settings_effects.h"
#include "ot3/settings_requests.h"
#include "ot3/settings_storage.h"
#include "settings_original.h"

/// Every correction of the settings: with it the right thing happens, without it (all others on) not.
namespace {

using namespace ot3::settings;
using ot3::test::all_but;
using ot3::test::FlashInMemory;
using ot3::test::kAsTheOriginal;

constexpr SettingsDeviations kFixed;

struct Setpoints {
    float lowest_c;
    float highest_c;
    float manual_c;
    bool operator==(const Setpoints&) const = default;
};

Setpoints after(Settings& settings, std::string_view body, const SettingsDeviations& fixes) {
    CHECK(save_config(settings, body, fixes).refusal == Refusal::None);
    return {settings.get<Id::ChMin>(), settings.get<Id::ChLimit>(), settings.get<Id::ManualSetpoint>()};
}

TEST_CASE("B12: the manual setpoint follows only real limits, and as they are stored") {
    constexpr SettingsDeviations kOld = all_but(&SettingsDeviations::manual_follows_real_limits);
    struct Case {
        const char* body;
        Setpoints fixed;
        Setpoints old;
    };
    for (const Case& run : {
             Case{R"({"chMin":37,"chMax":0})", {37.0F, 0.0F, 50.0F}, {37.0F, 0.0F, 0.0F}},
             Case{R"({"chMax":10})", {0.0F, 10.0F, 50.0F}, {0.0F, 10.0F, 10.0F}},
             Case{R"({"chMax":-4})", {0.0F, -4.0F, 50.0F}, {0.0F, -4.0F, -4.0F}},
             Case{R"({"chMax":10.5})", {0.0F, 10.5F, 10.5F}, {0.0F, 10.5F, 10.5F}},
             Case{R"({"chMin":50,"chMax":40})", {50.0F, 40.0F, 40.0F}, {50.0F, 40.0F, 40.0F}},
         }) {
        CAPTURE(run.body);
        Settings fixed;
        CHECK(after(fixed, run.body, kFixed) == run.fixed);
        Settings old;
        CHECK(after(old, run.body, kOld) == run.old);
    }
    for (const bool is_fixed : {true, false}) {
        Settings settings;
        settings.set<Id::ChLimit>(45.0F);
        settings.set<Id::ManualSetpoint>(40.0F);
        CHECK(after(settings, R"({"chMin":60})", is_fixed ? kFixed : kOld) ==
              Setpoints{45.0F, 45.0F, is_fixed ? 45.0F : 60.0F});
        settings.set<Id::ManualSetpoint>(2.0F);
        CHECK(after(settings, R"({"chMin":5})", is_fixed ? kFixed : kOld) ==
              Setpoints{0.0F, 45.0F, is_fixed ? 2.0F : 5.0F});
    }
}

TEST_CASE("B21: a restart that was asked for saves what waits") {
    for (const bool fixed : {true, false}) {
        CAPTURE(fixed);
        const SettingsDeviations fixes = fixed ? kFixed : all_but(&SettingsDeviations::saved_before_restart);
        Settings settings;
        FlashInMemory storage;
        Saver saver;
        settings.set<Id::RoomSp>(22.5F);
        CHECK(saver.pass(settings, storage, 1000, fixes).none());
        CHECK(saver.before_restart(settings, storage, fixes).none());
        CHECK(storage.entries.size() == (fixed ? 1 : 0));
        CHECK(settings.unsaved().none() == fixed);
        if (fixed) {
            CHECK(saver.before_restart(settings, storage, fixes).none());
            CHECK(storage.written.size() == 1);  // nothing waits: nothing is written
        }
    }
}

TEST_CASE("B21: what cannot be stored is told") {
    Settings settings;
    FlashInMemory storage;
    storage.broken_keys = {"roomSp"};
    Saver saver;
    settings.set<Id::RoomSp>(22.5F);
    CHECK(saver.before_restart(settings, storage, kFixed)[index_of(Id::RoomSp)]);
}

/// A schedule whose text has this length.
std::string long_schedule(std::size_t length) {
    const std::string head = R"({"x":")";
    const std::string end = R"("})";
    return head + std::string(length - head.size() - end.size(), 'a') + end;
}

TEST_CASE("B22: a schedule of 4000 characters or more is refused and the old one stays") {
    constexpr SettingsDeviations kOld = all_but(&SettingsDeviations::long_schedule_refused);
    for (const std::size_t length : {3999U, 4000U}) {
        for (const bool fixed : {true, false}) {
            CAPTURE(length);
            CAPTURE(fixed);
            const bool refused = fixed && length > 3999;
            Settings settings;
            const std::string body = R"({"skd_en":true,"tz":"UTC0","tz_id":1,"skd":)" + long_schedule(length) + "}";
            CHECK(save_schedule(settings, body, fixed ? kFixed : kOld).refusal ==
                  (refused ? Refusal::ScheduleTooLong : Refusal::None));
            CHECK(settings.get<Id::Schedule>().size() == (refused ? 2 : length));
            CHECK((settings.revision() == 0) == refused);
            Settings restored;
            std::string escaped;
            for (const char character : long_schedule(length)) {
                escaped += character == '"' ? std::string("\\\"") : std::string(1, character);
            }
            const RestoreOutcome outcome =
                restore_backup(restored, R"({"schedule":")" + escaped + "\"}", fixed ? kFixed : kOld);
            CHECK(outcome.skipped[index_of(Id::Schedule)] == refused);
            CHECK(restored.get<Id::Schedule>().size() == (refused ? 2 : length));
        }
    }
}

TEST_CASE("B123: a schedule that is no object is refused and the old one stays") {
    constexpr const char* kOldSchedule = R"({"mo":[{"t":"7:00","v":20}]})";
    for (const std::string skd : {R"("unavailable")", R"("")", R"("[1]")", "5", "false", "[]", R"("{'mo':[")",
                                  R"("{}")", R"(" {'mo':[]} ")", R"({"mo":[]})"}) {
        CAPTURE(skd);
        const bool is_object = skd.find("}") != std::string::npos;
        const std::string body = R"({"skd":)" + skd + R"(,"skd_en":true,"tz_id":1,"tz":"UTC0"})";
        Settings settings;
        REQUIRE(settings.set(Id::Schedule, kOldSchedule));
        const std::uint32_t before = settings.revision();
        CHECK(save_schedule(settings, body, kFixed).refusal == (is_object ? Refusal::None : Refusal::NoSchedule));
        CHECK((settings.get<Id::Schedule>() == kOldSchedule) == !is_object);
        CHECK((settings.revision() == before) == !is_object);
        CHECK(save_schedule(settings, body, all_but(&SettingsDeviations::schedule_checked)).refusal == Refusal::None);
        CHECK(settings.get<Id::Schedule>() != kOldSchedule);
    }
}

TEST_CASE("B111: a password that is too long to log in with is refused") {
    struct Case {
        std::string written;
        bool fits;
    };
    std::string umlauts;
    std::string escaped;
    for (int count = 0; count < 120; ++count) {
        umlauts += "ä";
        escaped += R"(\u00e4)";
    }
    for (const Case& run : {
             Case{std::string(152, 'x'), true},
             Case{std::string(kLongestPassword, 'x'), true},
             Case{std::string(kLongestPassword + 1, 'x'), false},
             Case{std::string(3000, 'x'), false},
             Case{umlauts + "x", true},
             Case{umlauts + "xx", false},
             Case{escaped + "x", true},
             Case{escaped + "xx", false},
             Case{R"(\")" + std::string(kLongestPassword - 1, 'x'), true},
         }) {
        CAPTURE(run.written);
        const std::string body = R"({"chMin":35,"webAuthPass":")" + run.written + R"("})";
        Settings settings;
        const ConfigOutcome outcome = save_config(settings, body, kFixed);
        CHECK(outcome.refusal == (run.fits ? Refusal::None : Refusal::PasswordTooLong));
        CHECK(outcome.new_password.has_value() == run.fits);
        CHECK((settings.revision() == 0) == !run.fits);
        const auto original = save_config(settings, body, all_but(&SettingsDeviations::password_length_checked));
        CHECK(original.refusal == Refusal::None);
        CHECK(original.new_password.has_value());
    }
}

TEST_CASE("B48: the time-out for MQTT") {
    constexpr SettingsDeviations kOld = all_but(&SettingsDeviations::mqtt_timeout_used);
    Settings settings;
    CHECK(mqtt_timeout_ms(settings, kFixed) == 10000);  // the default 200
    for (const auto& [stored, used] : {std::pair{1000, 10000U},
                                       {1001, 1001U},
                                       {60000, 60000U},
                                       {60001, 60000U},
                                       {2147483647, 60000U},
                                       {-5, 10000U}}) {
        CAPTURE(stored);
        settings.set<Id::MqttTimeout>(stored);
        CHECK(mqtt_timeout_ms(settings, kFixed) == used);
        CHECK(mqtt_timeout_ms(settings, kOld) == 10000);
    }
}

TEST_CASE("B49: Bluetooth without an address keeps the stored one, or is refused") {
    for (const char* body :
         {R"({"mode":"Bluetooth"})", R"({"mode":"Bluetooth","selectedDevice":null})",
          R"({"mode":"Bluetooth","selectedDevice":""})", R"({"mode":"Bluetooth","selectedDevice":5})"}) {
        CAPTURE(body);
        Settings settings;
        CHECK(save_sensor_config(settings, body, kFixed) == Refusal::NoSensorAddress);
        CHECK(settings.revision() == 0);
        REQUIRE(settings.set(Id::BleSensorAddr, "null"));  // by the original
        CHECK(save_sensor_config(settings, body, kFixed) == Refusal::NoSensorAddress);
        REQUIRE(settings.set(Id::BleSensorAddr, "a4:c1:38:01:02:03"));
        CHECK(save_sensor_config(settings, body, kFixed) == Refusal::None);
        CHECK(settings.get<Id::TempSource>() == 2);
        CHECK(settings.get<Id::BleSensorAddr>() == "a4:c1:38:01:02:03");
        CHECK(save_sensor_config(settings, body, kAsTheOriginal) == Refusal::None);
        CHECK(settings.get<Id::BleSensorAddr>() != "a4:c1:38:01:02:03");
    }
}

TEST_CASE("a text that is no address of a Bluetooth sensor is refused on every way in") {
    constexpr SettingsDeviations kOld = all_but(&SettingsDeviations::sensor_address_checked);
    const std::string too_long(300, 'a');
    for (const std::string& address : {std::string("null"), std::string("a4:c1"), std::string(R"(a4:c1:38:01:02\n03)"),
                                       std::string("A4:C1:38:01:02:03"), std::string("a4:c1:38:01:02:03 "),
                                       std::string("a4-c1-38-01-02-03"), std::string("g4:c1:38:01:02:03"), too_long}) {
        CAPTURE(address);
        const std::string request = R"({"mode":"Bluetooth","selectedDevice":")" + address + "\"}";
        const std::string backup = R"({"bleSensorAddr":")" + address + "\"}";
        Settings settings;
        CHECK(save_sensor_config(settings, request, kFixed) == Refusal::SensorAddress);
        CHECK(restore_backup(settings, backup, kFixed).skipped[index_of(Id::BleSensorAddr)]);
        CHECK(settings.revision() == 0);

        CHECK(save_sensor_config(settings, request, kOld) == Refusal::None);
        CHECK(settings.get<Id::BleSensorAddr>().size() >= 4);
        Settings restored;
        CHECK(restore_backup(restored, backup, kOld).skipped.none());
        CHECK(restored.get<Id::BleSensorAddr>() == settings.get<Id::BleSensorAddr>());
    }
    Settings settings;
    CHECK(save_sensor_config(settings, R"({"mode":"Bluetooth","selectedDevice":"a4:c1:38:0f:e2:03"})", kFixed) ==
          Refusal::None);
    CHECK(settings.get<Id::BleSensorAddr>() == "a4:c1:38:0f:e2:03");
    CHECK(restore_backup(settings, R"({"bleSensorAddr":""})", kFixed).skipped.none());
    CHECK(settings.get<Id::BleSensorAddr>().empty());
}

TEST_CASE("B60: the room setpoint follows the limits on every way in") {
    for (const bool fixed : {true, false}) {
        CAPTURE(fixed);
        const SettingsDeviations fixes = fixed ? kFixed : all_but(&SettingsDeviations::setpoint_follows_limits);
        Settings settings;
        CHECK(save_config(settings, R"({"roomSpMin":22})", fixes).refusal == Refusal::None);
        CHECK(settings.get<Id::RoomSp>() == (fixed ? 22.0F : 21.0F));
        CHECK(restore_backup(settings, R"({"roomSp":28,"RoomSpMax":25})", fixes).skipped.none());
        CHECK(settings.get<Id::RoomSp>() == (fixed ? 25.0F : 28.0F));

        FlashInMemory storage;
        storage.put("roomSp", 28.0F);
        storage.put("RoomSpMax", std::uint8_t{25});
        Settings loaded;
        const auto named = load_settings(loaded, storage, fixes);
        CHECK(named[index_of(Id::RoomSp)] == fixed);
        CHECK(named.count() == (fixed ? 1 : 0));
        CHECK(loaded.get<Id::RoomSp>() == (fixed ? 25.0F : 28.0F));
        CHECK(loaded.unsaved().none());  // a start alone writes nothing
        CHECK(loaded.revision() == 0);

        settings.set<Id::RoomSp>(-3.0F);  // for example by MQTT
        put_right(settings, fixes);
        CHECK(settings.get<Id::RoomSp>() == (fixed ? 22.0F : -3.0F));
    }
}

TEST_CASE("B113: room limits that are equal or the wrong way round are refused") {
    constexpr SettingsDeviations kOld = all_but(&SettingsDeviations::room_limits_checked);
    for (const char* body : {R"({"roomSpMin":20,"roomSpMax":20,"pidKp":5})", R"({"roomSpMin":25,"roomSpMax":15})",
                             R"({"roomSpMin":30})", R"({"roomSpMax":5.9})"}) {
        CAPTURE(body);
        Settings settings;
        CHECK(save_config(settings, body, kFixed).refusal == Refusal::RoomLimits);
        CHECK(settings.revision() == 0);
        CHECK(save_config(settings, body, kOld).refusal == Refusal::None);
        CHECK(settings.revision() > 0);
    }
    Settings settings;
    CHECK(save_config(settings, R"({"roomSpMin":20,"roomSpMax":21})", kFixed).refusal == Refusal::None);
    CHECK(save_config(settings, R"({"roomSpMin":31,"roomSpMax":"x"})", kFixed).refusal == Refusal::None);
    CHECK(settings.get<Id::RoomSpMin>() == 20);
}

TEST_CASE("B113: equal limits that the original has stored do not stop other changes") {
    Settings settings;
    settings.set<Id::RoomSpMin>(20);
    settings.set<Id::RoomSpMax>(20);
    CHECK(save_config(settings, R"({"pidKp":5})", kFixed).refusal == Refusal::None);
    CHECK(settings.get<Id::PidKp>() == 5.0F);
    CHECK(restore_backup(settings, R"({"RoomSpMin":20,"RoomSpMax":20})", kFixed).skipped.none());
}

TEST_CASE("decision 65: outside source 3 stays on every way in, and the original finds it again") {
    Settings configured;
    CHECK(save_config(configured, R"({"outsideSource":3})", kFixed).refusal == Refusal::None);
    CHECK(configured.get<Id::OutTempSrc>() == 3);
    Settings restored;
    CHECK(restore_backup(restored, R"({"OutTempSrc":3})", kFixed).skipped.none());
    CHECK(restored.get<Id::OutTempSrc>() == 3);
    FlashInMemory storage;
    CHECK(Saver().before_restart(restored, storage, kFixed).none());
    CHECK(storage.number<std::uint8_t>("OutTempSrc") == 3);
    Settings loaded;
    CHECK(load_settings(loaded, storage, kFixed).none());
    CHECK(loaded.get<Id::OutTempSrc>() == 3);
    CHECK(loaded.unsaved().none());
}

TEST_CASE("F01, F02, F06: our own switches") {
    for (const auto& [id, standard] :
         {std::pair{Id::OpenWindowEn, true}, {Id::SensorFallback, false}, {Id::ExhaustOther, false}}) {
        CAPTURE(row_of(id).key);
        const auto body = [key = std::string(row_of(id).key)](bool on) {
            return "{\"" + key + "\":" + (on ? "true}" : "false}");
        };
        Settings settings;
        FlashInMemory storage;
        CHECK(load_settings(settings, storage, kFixed).none());
        CHECK(settings.value(id) == Value(standard));
        CHECK(save_config(settings, body(!standard), kFixed).refusal == Refusal::None);
        CHECK(settings.value(id) == Value(!standard));
        CHECK(restore_backup(settings, R"({"pidKp":20})", kFixed).skipped.none());  // a backup of the original
        CHECK(settings.value(id) == Value(!standard));
        CHECK(restore_backup(settings, body(standard), kFixed).skipped.none());
        CHECK(settings.value(id) == Value(standard));
    }
}

TEST_CASE("F07: how much warmer a boost is and how long it takes, within their ranges") {
    Settings settings;
    FlashInMemory storage;
    CHECK(load_settings(settings, storage, kFixed).none());
    const auto is = [&settings](float warmer_k, std::int32_t minutes) {
        return settings.get<Id::BoostDelta>() == warmer_k && settings.get<Id::BoostMinutes>() == minutes;
    };
    CHECK(is(2.0F, 60));
    CHECK(save_config(settings, R"({"boostDelta":0.5,"boostMinutes":15})", kFixed).refusal == Refusal::None);
    CHECK(is(0.5F, 15));
    CHECK(save_config(settings, R"({"boostDelta":5,"boostMinutes":720})", kFixed).refusal == Refusal::None);
    CHECK(is(5.0F, 720));
    for (const char* outside : {R"({"boostDelta":0.4,"boostMinutes":14})", R"({"boostDelta":5.1,"boostMinutes":721})",
                                R"({"boostDelta":-1,"boostMinutes":0})", R"({"boostDelta":"2","boostMinutes":60.5})"}) {
        CAPTURE(outside);
        CHECK(save_config(settings, outside, kFixed).refusal == Refusal::None);
        CHECK(is(5.0F, 720));
        CHECK(restore_backup(settings, outside, kFixed).skipped.count() == 2);
        CHECK(is(5.0F, 720));
    }
    CHECK(restore_backup(settings, R"({"pidKp":20})", kFixed).skipped.none());  // a backup of the original
    CHECK(is(5.0F, 720));

    Saver saver;
    CHECK(saver.before_restart(settings, storage, kFixed).none());
    Settings restarted;
    CHECK(load_settings(restarted, storage, kFixed).none());
    CHECK(restarted.get<Id::BoostDelta>() == 5.0F);
    CHECK(restarted.get<Id::BoostMinutes>() == 720);
}

TEST_CASE("a stored boost outside its ranges counts as missing: 0 minutes would be a boost without an end") {
    for (const std::int32_t minutes : {0, -1, 14, 721}) {
        FlashInMemory storage;
        storage.ours.put("boostMinutes", minutes);
        storage.ours.put("boostDelta", 9.0F);
        Settings settings;
        CHECK(load_settings(settings, storage, kFixed).count() == 2);
        CHECK(settings.get<Id::BoostMinutes>() == 60);
        CHECK(settings.get<Id::BoostDelta>() == 2.0F);
    }
}

TEST_CASE("the texts of the refusals") {
    CHECK(text_of(Refusal::RoomLimits) == "'roomSpMin' must be below 'roomSpMax'; nothing was changed");
    CHECK(text_of(Refusal::ScheduleTooLong).starts_with("The schedule is too long (3999 characters"));
    CHECK(text_of(Refusal::NoSensorAddress) == "No Bluetooth sensor was chosen; nothing was changed");
}

}  // namespace
