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

/// Every correction that a restored backup needs: with it the right thing happens, without it (all others on) not.
namespace {

using namespace ot3::settings;
using ot3::test::all_but;
using ot3::test::FlashInMemory;

constexpr SettingsDeviations kFixed;

std::string hash_of(std::size_t length) {
    std::string hash;
    while (hash.size() < length) {
        hash += "0123456789abcdefABCDEF";
    }
    return hash.substr(0, length);
}

std::string answer_of(const RestoreOutcome& outcome) {
    struct Sink final : TextSink {
        bool put(std::string_view piece) override {
            text += piece;
            return true;
        }
        std::string text;
    };
    Sink sink;
    CHECK(write_answer(outcome, sink));
    return sink.text;
}

TEST_CASE("B23: values that cannot be used are skipped and told, the rest is taken") {
    constexpr const char* kBackup =
        R"({"pidKp":20,"RoomSpMin":31,"RoomSpMax":4,"RoomSpStep":0,
            "OwFaultCntIgn":-1,"tempSource":4,"memberId":256,"modLevel":101,"chMode":"nonsense",
            "dhwMode":"","IntSensOffs":127,"ExtSensOffs":129,"mqttPort":"1883","unknown":5,"mqttIp":null,"mqttUser":""})";
    Settings settings;
    const RestoreOutcome outcome = restore_backup(settings, kBackup, kFixed);
    CHECK(settings.revision() == 1);
    CHECK(settings.get<Id::PidKp>() == 20.0F);
    CHECK(answer_of(outcome) ==
          "OK. Skipped, because the value cannot be used: RoomSpMin, RoomSpMax, IntSensOffs, ExtSensOffs, "
          "OwFaultCntIgn, tempSource, mqttPort, RoomSpStep, chMode, dhwMode, memberId, modLevel");
    Settings old;
    SettingsDeviations unchecked = all_but(&SettingsDeviations::backup_checked);
    unchecked.senseless_refused = false;
    unchecked.room_limits_checked = false;
    const RestoreOutcome all_taken = restore_backup(old, kBackup, unchecked);
    CHECK(answer_of(all_taken) == "OK");
    CHECK(old.get<Id::ChMode>() == "nonsense");
    CHECK(old.get<Id::TempSource>() == 4);
}

TEST_CASE("B23: the edges of what is taken") {
    Settings settings;
    settings.set<Id::RoomSpMax>(25);
    const RestoreOutcome outcome = restore_backup(
        settings,
        R"({"HaStatePeriod":0,"RoomSpMin":0,"RoomSpMax":30,"RoomSpStep":0.01,"OwFaultThrsh":15,"OwFaultCntIgn":10,
            "tempSource":3,"memberId":0,"modLevel":0,"sensorFailSp":0,"chMode":"cool","dhwMode":"off",
            "IntSensOffs":126,"ExtSensOffs":130,"chMin":500})",
        kFixed);
    CHECK(outcome.skipped.none());
    CHECK(answer_of(outcome) == "OK");
    CHECK(settings.get<Id::IntSensOffs>() == 126);
    CHECK(settings.get<Id::ChMin>() == 500.0F);
    CHECK(settings.get<Id::HaStatePeriod>() == 0);
    CHECK(settings.get<Id::RoomSpMax>() == 30);
}

TEST_CASE("B23: without a hash of 96 hexadecimal digits the login counts as off") {
    constexpr SettingsDeviations kOld = all_but(&SettingsDeviations::backup_checked);
    std::string no_digit = hash_of(96);
    no_digit[50] = 'g';
    std::string no_upper_digit = hash_of(96);
    no_upper_digit[50] = 'G';
    for (const std::string& hash : {hash_of(95), hash_of(97), no_digit, no_upper_digit, std::string(), hash_of(96)}) {
        CAPTURE(hash);
        const bool good = hash == hash_of(96);
        Settings settings;
        const RestoreOutcome outcome =
            restore_backup(settings, R"({"webAuthEn":true,"webAuthHash":")" + hash + "\"}", kFixed);
        CHECK(settings.get<Id::WebAuthEn>());
        CHECK(login_is_on(settings, kFixed) == good);
        CHECK(outcome.page_is_open == !good);
        CHECK(outcome.skipped[index_of(Id::WebAuthHash)] == (!good && !hash.empty()));
        CHECK(answer_of(outcome).ends_with("not protected until a password is set") == !good);

        // The same if it was stored by the original, or only one of the two entries was written.
        Settings stored;
        REQUIRE(stored.set(Id::WebAuthHash, hash));
        stored.set<Id::WebAuthEn>(true);
        CHECK(login_is_on(stored, kFixed) == good);
        CHECK(login_is_on(stored, kOld));
        stored.set<Id::WebAuthEn>(false);
        CHECK_FALSE(login_is_on(stored, kFixed));
    }
}

TEST_CASE("B23: the hash of a backup replaces the stored one only if there is one in it") {
    Settings settings;
    REQUIRE(settings.set(Id::WebAuthHash, hash_of(96)));
    CHECK_FALSE(restore_backup(settings, R"({"webAuthEn":true})", kFixed).page_is_open);
    CHECK_FALSE(restore_backup(settings, R"({"webAuthHash":"cut"})", kFixed).page_is_open);
    CHECK(login_is_on(settings, kFixed));
    CHECK(restore_backup(settings, R"({"webAuthHash":""})", kFixed).page_is_open);
}

TEST_CASE("B23: with a damaged hash the page switches the login on only with a new password") {
    for (const bool fixed : {true, false}) {
        CAPTURE(fixed);
        Settings settings;
        REQUIRE(settings.set(Id::WebAuthHash, "damaged"));
        (void)save_config(settings, R"({"webAuthEn":true})",
                          fixed ? kFixed : all_but(&SettingsDeviations::backup_checked));
        CHECK(settings.get<Id::WebAuthEn>() == !fixed);
        const ConfigOutcome outcome = save_config(settings, R"({"webAuthEn":true,"webAuthPass":"x"})", kFixed);
        CHECK(outcome.login_waits);
        CHECK_FALSE(store_password_hash(settings, outcome, hash_of(95) + "x"));
        CHECK(store_password_hash(settings, outcome, hash_of(96)));
        CHECK(login_is_on(settings, kFixed));
    }
}

TEST_CASE("a refused piece ends the answer to a backup") {
    struct Sink final : TextSink {
        bool put(std::string_view) override {
            --left;
            return left >= 0;
        }
        int left = 0;
    };
    RestoreOutcome outcome;
    outcome.skipped[0] = true;
    outcome.page_is_open = true;
    for (const int pieces : {0, 1, 2, 3, 4}) {
        CAPTURE(pieces);
        Sink sink;
        sink.left = pieces;
        CHECK(write_answer(outcome, sink) == (pieces == 4));
    }
}

TEST_CASE("B85: a filter factor that is not above 0 and at most 1 is not taken from a backup") {
    constexpr SettingsDeviations kOld = all_but(&SettingsDeviations::filter_factor_checked);
    for (const auto& [factor, good] :
         {std::pair{"0", false}, {"-0.5", false}, {"1.0001", false}, {"2.5", false}, {"1", true}, {"0.001", true}}) {
        CAPTURE(factor);
        const std::string body = std::string(R"({"roomTempFilter":)") + factor + "}";
        Settings settings;
        CHECK(restore_backup(settings, body, kFixed).skipped[index_of(Id::RoomTempFilter)] == !good);
        CHECK((settings.revision() == 1) == good);
        Settings old;
        (void)restore_backup(old, body, kOld);
        CHECK(old.revision() == 1);
    }
}

TEST_CASE("B123: a schedule in a backup that is none is skipped and told, the old one stays") {
    constexpr const char* kStored = R"({"mo":[{"t":"07:00","v":21.5}]})";
    for (const char* sent : {"unavailable", "", "[1]", "5", "{'mo':[", R"({\"mo\":[{\"t\":\"07:00\",\"v\":21},]})"}) {
        CAPTURE(sent);
        const std::string backup = std::string(R"({"pidKp":20,"schedule":")") + sent + "\"}";
        Settings settings;
        REQUIRE(settings.set(Id::Schedule, kStored));
        const RestoreOutcome outcome = restore_backup(settings, backup, kFixed);
        CHECK(answer_of(outcome) == "OK. Skipped, because the value cannot be used: schedule");
        CHECK(settings.get<Id::Schedule>() == kStored);
        CHECK(settings.get<Id::PidKp>() == 20.0F);
        CHECK(restore_backup(settings, backup, all_but(&SettingsDeviations::schedule_checked)).skipped.none());
        CHECK(settings.get<Id::Schedule>() != kStored);
    }
    Settings settings;
    CHECK(restore_backup(settings, R"({"schedule":"{\"mo\":[]}"})", kFixed).skipped.none());
    CHECK(settings.get<Id::Schedule>() == R"({"mo":[]})");
}

TEST_CASE("B60: putting right gives the same value however often, also with limits the wrong way round") {
    struct Case {
        std::uint8_t lowest;
        std::uint8_t highest;
        float setpoint_c;
        float right_c;
    };
    for (const Case& run : {Case{25, 15, 21.0F, 21.0F}, Case{25, 15, 28.0F, 25.0F}, Case{25, 15, 10.0F, 15.0F},
                            Case{15, 25, 10.0F, 15.0F}, Case{15, 25, 28.0F, 25.0F}, Case{20, 20, 21.0F, 20.0F}}) {
        CAPTURE(run.lowest);
        CAPTURE(run.setpoint_c);
        FlashInMemory storage;
        storage.put("RoomSpMin", run.lowest);
        storage.put("RoomSpMax", run.highest);
        storage.put("roomSp", run.setpoint_c);
        Settings settings;
        const auto named = load_settings(settings, storage, kFixed);
        CHECK(named[index_of(Id::RoomSp)] == (run.setpoint_c != run.right_c));
        CHECK(named.count() == (run.setpoint_c != run.right_c ? 1 : 0));
        CHECK(settings.get<Id::RoomSp>() == run.right_c);
        for (int time = 0; time < 3; ++time) {
            put_right(settings, kFixed);
            CHECK(settings.get<Id::RoomSp>() == run.right_c);
            CHECK(save_config(settings, R"({"pidKp":5})", kFixed).refusal == Refusal::None);
            CHECK(settings.get<Id::RoomSp>() == run.right_c);
        }
    }
}

TEST_CASE("B113: a backup with wrong limits leaves the old ones") {
    for (const char* body : {R"({"RoomSpMin":20,"RoomSpMax":20,"pidKp":5})", R"({"RoomSpMin":25,"RoomSpMax":15})"}) {
        CAPTURE(body);
        Settings settings;
        const RestoreOutcome outcome = restore_backup(settings, body, kFixed);
        CHECK(outcome.skipped.count() == 2);
        CHECK(settings.get<Id::RoomSpMin>() == 5);
        CHECK(settings.get<Id::RoomSpMax>() == 30);
        Settings old;
        CHECK(restore_backup(old, body, all_but(&SettingsDeviations::room_limits_checked)).skipped.none());
        CHECK(old.get<Id::RoomSpMin>() >= old.get<Id::RoomSpMax>());
    }
}

}  // namespace
