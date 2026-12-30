#include "full_storage.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <bitset>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "cut_storage.h"
#include "memory_storage.h"
#include "ot3/settings_checks.h"
#include "ot3/settings_effects.h"
#include "ot3/settings_requests.h"
#include "ot3/settings_storage.h"
#include "settings_original.h"

/// B190 and B191: the login and a reset while the storage of the original is full, or the power goes in between.
namespace {

using namespace ot3::settings;
using ot3::test::all_but;
using ot3::test::CutStorage;
using ot3::test::EntriesInMemory;
using ot3::test::FullStorage;
using ot3::test::MemoryStorage;

constexpr std::uint32_t kHourMs = 3'600'000;
constexpr std::string_view kOldPassword =
    "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
constexpr std::string_view kNewPassword =
    "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210";

/// What the original finds: "on" without a password that can be used refuses everybody.
bool is_locked(EntriesInMemory& storage) {
    return storage.number<std::uint8_t>("webAuthEn") == 1 &&
           !is_password_hash(storage.text("webAuthHash").value_or(""));
}

void put_login(EntriesInMemory& storage, bool is_on, std::string_view password) {
    storage.put("webAuthEn", static_cast<std::uint8_t>(is_on));
    storage.put_text("webAuthHash", password);
}

TEST_CASE("B190: the first password with few free places: on is not stored without it, both are told") {
    constexpr int kPlacesOfBoth = 6;
    for (const bool fixed : {true, false}) {
        for (int free = 0; free <= kPlacesOfBoth; ++free) {
            CAPTURE(fixed);
            CAPTURE(free);
            const SettingsDeviations fixes =
                fixed ? SettingsDeviations{} : all_but(&SettingsDeviations::password_before_login);
            FullStorage storage;
            storage.free_places = free;
            MemoryStorage ours;
            Settings settings;
            CHECK(settings.set(Id::WebAuthHash, kNewPassword));
            settings.set<Id::WebAuthEn>(true);
            Saver saver;
            const std::bitset<kCount> failed = saver.before_restart(settings, {storage, ours}, fixes);
            CHECK((failed == settings.not_stored()));
            const bool fits = free == kPlacesOfBoth;
            CHECK(failed[index_of(Id::WebAuthHash)] == !(fits || (fixed && free == kPlacesOfBoth - 1)));
            CHECK(is_locked(storage) == (!fixed && free > 0 && !fits));
            if (fixed) {
                CHECK(failed[index_of(Id::WebAuthEn)] == !fits);
                CHECK(login_is_on(settings, fixes));  // in use until the restart
                storage.free_places = kPlacesOfBoth;
                CHECK(saver.pass(settings, {storage, ours}, kHourMs, fixes).none());  // the next try
                CHECK(settings.not_stored().none());
                CHECK(storage.number<std::uint8_t>("webAuthEn") == 1);
                CHECK(storage.text("webAuthHash") == kNewPassword);
            }
        }
    }
}

/// What somebody does with the login: `to_on` and `to_password` are the settings after it.
struct LoginChange {
    bool from_on;
    std::string_view from_password;
    bool to_on;
    std::string_view to_password;
};

/// The storage after a save that ends after some changes of the flash, while it refuses some keys.
void change_login(MemoryStorage& storage, const LoginChange& change, int changes, const SettingsDeviations& fixes) {
    MemoryStorage ours;
    Settings settings;
    CHECK(load_settings(settings, {storage, ours}, fixes).none());
    settings.set<Id::WebAuthEn>(change.to_on);
    CHECK(settings.set(Id::WebAuthHash, change.to_password));
    int changes_left = changes;
    CutStorage cut(storage, changes_left);
    static_cast<void>(Saver().before_restart(settings, {cut, ours}, fixes));
}

TEST_CASE("B190: whatever is refused and wherever the power goes, nobody is locked out, also without B191") {
    for (const LoginChange& change : {
             LoginChange{false, "", true, kNewPassword},            // the first password
             LoginChange{false, kOldPassword, true, kNewPassword},  // on again, with a new one
             LoginChange{true, kOldPassword, true, kNewPassword},   // changed
             LoginChange{true, kOldPassword, false, kOldPassword},  // switched off
             LoginChange{true, kOldPassword, false, kNewPassword},  // off and changed
             LoginChange{true, kOldPassword, false, ""},            // a reset
             LoginChange{true, kOldPassword, true, ""},             // a restored file
             LoginChange{false, "", true, ""},                      // the same, or the console
         }) {
        for (const std::set<std::string>& refused :
             {std::set<std::string>{}, {"webAuthEn"}, {"webAuthHash"}, {"webAuthEn", "webAuthHash"}}) {
            for (int changes = 0; changes <= 4; ++changes) {
                for (const SettingsDeviations& fixes :
                     {SettingsDeviations{}, all_but(&SettingsDeviations::refused_default_erased)}) {
                    CAPTURE(change.from_on);
                    CAPTURE(change.to_on);
                    CAPTURE(change.to_password);
                    CAPTURE(refused.size());
                    CAPTURE(changes);
                    CAPTURE(fixes.refused_default_erased);
                    MemoryStorage storage;
                    put_login(storage, change.from_on, change.from_password);
                    storage.broken_keys = refused;
                    change_login(storage, change, changes, fixes);
                    CHECK_FALSE(is_locked(storage));
                }
            }
        }
    }
}

TEST_CASE("B190: on without a password waits for one, and is stored together with it") {
    MemoryStorage storage;
    MemoryStorage ours;
    Settings settings;
    settings.set<Id::WebAuthEn>(true);
    Saver saver;
    CHECK(saver.before_restart(settings, {storage, ours}, {}).count() == 1);
    CHECK(settings.not_stored()[index_of(Id::WebAuthEn)]);
    CHECK_FALSE(storage.number<std::uint8_t>("webAuthEn").has_value());
    CHECK(settings.set(Id::WebAuthHash, kNewPassword));
    CHECK(saver.pass(settings, {storage, ours}, 1000, {}).none());
    CHECK(saver.pass(settings, {storage, ours}, 6000, {}).none());
    CHECK(settings.not_stored().none());
    CHECK(storage.number<std::uint8_t>("webAuthEn") == 1);
}

TEST_CASE("B190: the next try of one half of the login does not overtake a new change of the other") {
    constexpr std::uint32_t kChangeMs = kHourMs - 1000;
    constexpr std::uint32_t kAfterMs = kHourMs + 1000;  // the next try begins the 5 s of a change anew
    constexpr std::uint32_t kDueMs = kAfterMs + 5000;
    MemoryStorage storage;
    MemoryStorage ours;
    Settings settings;
    Saver saver;
    SUBCASE("on has waited, and now somebody sets a password") {
        settings.set<Id::WebAuthEn>(true);
        CHECK(saver.before_restart(settings, {storage, ours}, {}).count() == 1);
        CHECK(settings.set(Id::WebAuthHash, kNewPassword));
        static_cast<void>(saver.pass(settings, {storage, ours}, kChangeMs, {}));
        static_cast<void>(saver.pass(settings, {storage, ours}, kHourMs, {}));  // the next try
        CHECK_FALSE(is_locked(storage));
        CHECK(saver.pass(settings, {storage, ours}, kAfterMs, {}).none());
        CHECK(saver.pass(settings, {storage, ours}, kDueMs, {}).none());
        CHECK(storage.number<std::uint8_t>("webAuthEn") == 1);
        CHECK(storage.text("webAuthHash") == kNewPassword);
    }
    SUBCASE("a password that was taken away has waited, and now somebody switches off") {
        put_login(storage, true, kOldPassword);
        CHECK(load_settings(settings, {storage, ours}, {}).none());
        CHECK(settings.set(Id::WebAuthHash, ""));
        CHECK(saver.before_restart(settings, {storage, ours}, {}).count() == 1);
        settings.set<Id::WebAuthEn>(false);
        static_cast<void>(saver.pass(settings, {storage, ours}, kChangeMs, {}));
        static_cast<void>(saver.pass(settings, {storage, ours}, kHourMs, {}));
        CHECK_FALSE(is_locked(storage));
        static_cast<void>(saver.pass(settings, {storage, ours}, kAfterMs, {}));
        static_cast<void>(saver.pass(settings, {storage, ours}, kDueMs, {}));
        CHECK(storage.number<std::uint8_t>("webAuthEn") == 0);
    }
}

/// Every setting of the original with another value than its default.
void change_all(Settings& settings) {
    for (const Row& row : kTable) {
        if (is_ours(row.id)) {
            continue;
        }
        if (const bool* flag = std::get_if<bool>(&row.standard)) {
            CHECK(settings.set(row.id, !*flag));
        } else if (const std::uint8_t* byte = std::get_if<std::uint8_t>(&row.standard)) {
            CHECK(settings.set(row.id, static_cast<std::uint8_t>(*byte == 1 ? 2 : 1)));
        } else if (const std::int32_t* whole = std::get_if<std::int32_t>(&row.standard)) {
            CHECK(settings.set(row.id, *whole + 1));
        } else if (const float* number = std::get_if<float>(&row.standard)) {
            CHECK(settings.set(row.id, *number + 1.0F));
        } else {
            CHECK(settings.set(row.id, "x"));
        }
    }
    settings.set<Id::RoomSpMin>(10);
    settings.set<Id::RoomSpMax>(25);
    settings.set<Id::ModLevel>(50);
    settings.set<Id::MemberId>(1);
    settings.set<Id::RoomTempFilter>(0.5F);
    settings.set<Id::ChLimit>(45.0F);
    settings.set<Id::ManualSetpoint>(80.0F);
    CHECK(settings.set(Id::ChMode, "manual"));
    CHECK(settings.set(Id::DhwMode, "off"));
    CHECK(settings.set(Id::MqttIp, "192.0.2.7"));
    CHECK(settings.set(Id::WebAuthHash, kOldPassword));
    CHECK(settings.set(Id::BleSensorAddr, "a4:c1:38:00:00:01"));
    CHECK(settings.set(Id::Schedule, R"({"mo":[{"t":"06:00","v":20}]})"));
    CHECK(settings.set(Id::Tz, "UTC0"));
}

std::size_t count_changed(EntriesInMemory& storage, const SettingsDeviations& fixes) {
    MemoryStorage ours;
    Settings settings;
    static_cast<void>(load_settings(settings, {storage, ours}, fixes));
    return static_cast<std::size_t>(std::ranges::count_if(
        kTable, [&](const Row& row) { return !is_ours(row.id) && settings.value(row.id) != row.standard; }));
}

TEST_CASE("B191: a reset works with any number of free places") {
    constexpr int kEnough = 3;  // for each default alone
    for (const bool fixed : {true, false}) {
        for (const int free : {0, 1, 2, kEnough, 1000}) {
            CAPTURE(fixed);
            CAPTURE(free);
            const SettingsDeviations fixes =
                fixed ? SettingsDeviations{} : all_but(&SettingsDeviations::refused_default_erased);
            FullStorage storage;
            storage.free_places = 1000;
            MemoryStorage ours;
            Settings settings;
            change_all(settings);
            Saver saver;
            CHECK(saver.before_restart(settings, {storage, ours}, fixes).none());
            CHECK(count_changed(storage, fixes) > 90);
            storage.free_places = free;
            storage.written.clear();
            reset_to_defaults(settings);
            const std::bitset<kCount> failed = saver.before_restart(settings, {storage, ours}, fixes);
            CHECK(failed.none() == (fixed || free >= kEnough));
            CHECK(count_changed(storage, fixes) == failed.count());
            CHECK((count_changed(storage, fixes) == 0) == (fixed || free >= kEnough));
            CHECK((storage.number<std::uint8_t>("mqttIdTopics") == 1) == (fixed || free > 0));
            if (fixed && free == 0) {
                CHECK(storage.written == std::vector<std::string>{"mqttIdTopics"});  // all others are erased
            }
            if (free >= kEnough) {
                CHECK(storage.text("schedule") == "{}");  // with enough places as in the original
            }
        }
    }
}

TEST_CASE(
    "B191: wherever the power goes in a reset, nothing heats above the limit that was set, nobody is locked out") {
    for (const int free : {0, 1000}) {
        bool is_complete = false;
        for (int changes = 0; !is_complete; ++changes) {
            CAPTURE(free);
            CAPTURE(changes);
            REQUIRE(changes < 300);
            FullStorage storage;
            storage.free_places = 1000;
            MemoryStorage ours;
            Settings settings;
            change_all(settings);
            Saver saver;
            CHECK(saver.before_restart(settings, {storage, ours}, {}).none());
            storage.free_places = free;
            reset_to_defaults(settings);
            int changes_left = changes;
            CutStorage cut(storage, changes_left);
            static_cast<void>(saver.before_restart(settings, {cut, ours}, {}));
            is_complete = changes_left > 0;

            Settings restarted;
            CHECK(load_settings(restarted, {storage, ours}, {}).none());
            const bool is_off = restarted.get<Id::ChMode>() == "off";
            CHECK((is_off || restarted.get<Id::ChLimit>() == 45.0F));
            CHECK_FALSE(is_locked(storage));
            CHECK((!is_complete || count_changed(storage, {}) == 0));
        }
    }
}

TEST_CASE("B191: only a default is erased, and not where a missing entry means something else") {
    FullStorage storage;
    MemoryStorage ours;
    storage.put("pidKp", 20.0F);
    storage.put("mqttIdTopics", std::uint8_t{0});
    storage.put_text("mqttIp", "192.0.2.7");
    ours.put("pidFloor", 37.0F);
    ours.broken_keys = {"pidFloor"};
    Settings settings;
    CHECK(load_settings(settings, {storage, ours}, {}).none());
    settings.set<Id::PidKp>(25.0F);
    settings.set<Id::MqttIdTopics>(true);  // without an entry the next start would take the old topics
    settings.set<Id::PidFloor>(0.0F);      // without an entry the page would ask again
    Saver saver;
    CHECK(saver.before_restart(settings, {storage, ours}, {}).count() == 3);
    CHECK(storage.number<float>("pidKp") == 20.0F);
    CHECK(storage.number<std::uint8_t>("mqttIdTopics") == 0);
    CHECK(ours.number<float>("pidFloor") == 37.0F);
    settings.set<Id::PidKp>(30.0F);
    CHECK(saver.before_restart(settings, {storage, ours}, {}).count() == 1);  // the topics have a place now
    CHECK_FALSE(storage.number<float>("pidKp").has_value());
    CHECK(storage.number<std::uint8_t>("mqttIdTopics") == 1);
}

}  // namespace
