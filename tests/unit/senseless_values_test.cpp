#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "memory_storage.h"
#include "ot3/settings_checks.h"
#include "ot3/settings_config.h"
#include "ot3/settings_requests.h"
#include "ot3/settings_storage.h"
#include "settings_original.h"

/// docs/design-decisions.md, 59: a value is replaced only if it has no meaning, does not fit into its place, turns the
/// control around or takes away its end. Requests refuse exactly the same ones.
namespace {

using namespace ot3::settings;
using ot3::test::all_but;
using ot3::test::FlashInMemory;
using ot3::test::kAsTheOriginal;

constexpr SettingsDeviations kFixed;

struct Bound {
    Id id;
    const char* field;  ///< of /save-config; none if it has its own way in, or the original refuses more there
    std::array<const char*, 2> good;  ///< the last values that stay, as JSON
    std::array<const char*, 2> bad;   ///< the first ones that do not, or nothing
};

constexpr std::array kBounds = {
    Bound{Id::HeatingAlgo, "heatingAlgorithm", {"0", "3"}, {"4", "255"}},
    Bound{Id::OutTempSrc, "outsideSource", {"0", "6"}, {"7", "255"}},
    Bound{Id::ApplType, "applType", {"0", "3"}, {"4", "255"}},
    Bound{Id::OtMqttOut, "otMqttPub", {"0", "4"}, {"5", "255"}},
    Bound{Id::LegionellaDay, "legionellaDay", {"0", "6"}, {"-1", "7"}},
    Bound{Id::MinBurnSec, "minBurnSec", {"0", "65535"}, {"-1", "65536"}},
    Bound{Id::MinOffSec, "minOffSec", {"0", "65535"}, {"-1", "65536"}},
    Bound{Id::MaxCyclesH, "maxCyclesH", {"1", "255"}, {"0", "256"}},
    Bound{Id::MaxPreheatMin, "maxPreheatMin", {"0", "2147483647"}, {"-1", "-2147483648"}},
    Bound{Id::PidKp, "pidKp", {"0", "1e30"}, {"-0.001", "-1e30"}},
    Bound{Id::PidKi, "pidKi", {"0", "1e30"}, {"-0.001", "-1e30"}},
    Bound{Id::TrimAuth, "trimAuth", {"0", "1e30"}, {"-0.001", "-1e30"}},
    Bound{Id::RampLimit, "rampLimit", {"0", "1e30"}, {"-0.001", "-1e30"}},
    Bound{Id::FrostTemp, "frostTemp", {"-1e30", "30"}, {"30.01", "1e30"}},
    Bound{Id::DhwSp, nullptr, {"0", "100"}, {"-0.01", "100.01"}},
    Bound{Id::MqttPort, "mqttPort", {"0", "65535"}, {"-1", "65536"}},
    Bound{Id::TempSource, nullptr, {"0", "3"}, {"-1", "4"}},
    Bound{Id::ModLevel, nullptr, {"0", "100"}, {"-1", "101"}},
    Bound{Id::MemberId, nullptr, {"0", "255"}, {"-1", "256"}},
    Bound{Id::RoomSpStep, nullptr, {"0.01", "1e30"}, {"0.0099", "-0.5"}},
    Bound{Id::OwFaultCntIgn, nullptr, {"0", "10"}, {"-1", "11"}},
    Bound{Id::LearnM0, nullptr, {"10", "120"}, {"9.99", "120.01"}},
    Bound{Id::LearnFad, nullptr, {"-1e30", "1"}, {"1.01", "27.99"}},
    Bound{Id::LearnFad, nullptr, {"28", "85"}, {"85.01", "1e30"}},
};

std::string body_of(std::string_view name, std::string_view value) {
    return "{\"" + std::string(name) + "\":" + std::string(value) + "}";
}

/// The entry that the original leaves behind after a restore of this value.
void store_by_the_original(FlashInMemory& storage, Id id, const char* value) {
    Settings settings;
    REQUIRE(restore_backup(settings, body_of(row_of(id).key, value), kAsTheOriginal).skipped.none());
    CHECK(Saver().before_restart(settings, storage, kFixed).none());
}

TEST_CASE("a senseless value from the storage: the default counts, it is named, and its entry stays") {
    for (const Bound& bound : kBounds) {
        const std::string key(row_of(bound.id).key);
        CAPTURE(key);
        for (const char* value : bound.bad) {
            CAPTURE(value);
            FlashInMemory storage;
            store_by_the_original(storage, bound.id, value);
            REQUIRE(storage.entries.contains(key));
            const auto entry = storage.entries[key];
            Settings settings;
            const auto unusable = load_settings(settings, storage, kFixed);
            CHECK(unusable.count() == 1);
            CHECK(unusable[index_of(bound.id)]);
            CHECK(settings.value(bound.id) == row_of(bound.id).standard);
            settings.set<Id::DmRelease>(40.0F);
            CHECK(Saver().before_restart(settings, storage, kFixed).none());
            CHECK(storage.entries[key] == entry);

            Settings as_the_original;
            CHECK(load_settings(as_the_original, storage, kAsTheOriginal).none());
            CHECK(as_the_original.value(bound.id) != row_of(bound.id).standard);
        }
    }
}

TEST_CASE("a senseless value is refused by /save-config and by a restore, and named") {
    constexpr SettingsDeviations kOld = all_but(&SettingsDeviations::senseless_refused);
    for (const Bound& bound : kBounds) {
        CAPTURE(row_of(bound.id).key);
        for (const char* value : bound.bad) {
            CAPTURE(value);
            const std::string backup = body_of(row_of(bound.id).key, value);
            Settings settings;
            CHECK(restore_backup(settings, backup, kFixed).skipped[index_of(bound.id)]);
            CHECK(settings.revision() == 0);
            CHECK(restore_backup(settings, backup, kOld).skipped.none());
            CHECK(settings.revision() != 0);
            if (bound.field != nullptr) {
                const std::string request = body_of(bound.field, value);
                Settings changed;
                const ConfigOutcome outcome = save_config(changed, request, kFixed);
                REQUIRE(outcome.not_taken.names().size() == 1);
                CHECK(std::string_view(outcome.not_taken.names()[0]) == bound.field);
                CHECK(changed.revision() == 0);
                CHECK(save_config(changed, request, kOld).not_taken.names().empty());
                CHECK(changed.value(bound.id) == settings.value(bound.id));
            }
        }
    }
}

TEST_CASE("the last value that makes sense is taken on every way in and still in use after a restart") {
    for (const Bound& bound : kBounds) {
        CAPTURE(row_of(bound.id).key);
        for (const char* value : bound.good) {
            CAPTURE(value);
            FlashInMemory storage;
            Settings settings;
            CHECK(restore_backup(settings, body_of(row_of(bound.id).key, value), kFixed).skipped.none());
            if (bound.field != nullptr) {
                Settings changed;
                CHECK(save_config(changed, body_of(bound.field, value), kFixed).not_taken.names().empty());
                CHECK(changed.value(bound.id) == settings.value(bound.id));
            }
            CHECK(Saver().before_restart(settings, storage, kFixed).none());
            Settings restarted;
            CHECK(load_settings(restarted, storage, kFixed).none());
            CHECK(restarted.value(bound.id) == settings.value(bound.id));
        }
    }
}

TEST_CASE("the limits of the room setpoint: up to 30 for the lower one, 5 to 30 for the upper one make sense") {
    CHECK(is_usable(Id::RoomSpMin, std::uint8_t{0}, kFixed));
    CHECK(is_usable(Id::RoomSpMin, std::uint8_t{30}, kFixed));
    CHECK_FALSE(is_usable(Id::RoomSpMin, std::uint8_t{31}, kFixed));
    CHECK(is_usable(Id::RoomSpMax, std::uint8_t{30}, kFixed));
    CHECK_FALSE(is_usable(Id::RoomSpMax, std::uint8_t{31}, kFixed));
    CHECK_FALSE(is_usable(Id::RoomSpMax, std::uint8_t{255}, kFixed));
    CHECK(is_usable(Id::RoomSpMax, std::uint8_t{5}, kFixed));
    CHECK_FALSE(is_usable(Id::RoomSpMax, std::uint8_t{4}, kFixed));
}

TEST_CASE("hot water: an unknown or empty text is off, not the default, and its entry stays") {
    for (const char* stored : {"", "on", "Water", "heat"}) {
        CAPTURE(stored);
        FlashInMemory storage;
        storage.put_text("dhwMode", stored);
        Settings settings;
        const auto unusable = load_settings(settings, storage, kFixed);
        CHECK(unusable.count() == 1);
        CHECK(unusable[index_of(Id::DhwMode)]);
        CHECK(settings.get<Id::DhwMode>() == "off");
        CHECK(Saver().before_restart(settings, storage, kFixed).none());
        CHECK(storage.text("dhwMode") == stored);
        CHECK(set_hot_water_mode(settings, "off"));  // now it is a choice
        CHECK(Saver().before_restart(settings, storage, kFixed).none());
        CHECK(storage.text("dhwMode") == "off");
    }
    FlashInMemory storage;
    storage.put("dhwMode", 1);  // no text at all counts as missing in the original
    Settings settings;
    CHECK(load_settings(settings, storage, kFixed)[index_of(Id::DhwMode)]);
    CHECK(settings.get<Id::DhwMode>() == "water");
}

TEST_CASE("a rule for the time zone that cannot be read stays and is named, an empty schedule is not") {
    FlashInMemory storage;
    storage.put_text("tz", "Europe/Bucharest");
    storage.put_text("schedule", "");
    Settings settings;
    const auto unusable = load_settings(settings, storage, kFixed);
    CHECK(unusable.count() == 1);
    CHECK(unusable[index_of(Id::Tz)]);
    CHECK(settings.get<Id::Tz>() == "Europe/Bucharest");
    CHECK(settings.get<Id::Schedule>().empty());
    CHECK(load_settings(settings, storage, kAsTheOriginal).none());
    storage.put_text("tz", "EET-2EEST,M3.5.0/3,M10.5.0/4");
    CHECK(load_settings(settings, storage, kFixed).none());
    CHECK(restore_backup(settings, R"({"tz":"Europe/Bucharest"})", kFixed).skipped.none());
}

}  // namespace
