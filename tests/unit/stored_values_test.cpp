#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "memory_storage.h"
#include "ot3/settings_checks.h"
#include "ot3/settings_config.h"
#include "ot3/settings_requests.h"
#include "ot3/settings_storage.h"
#include "settings_original.h"

/// F11, A.3 and A.5: what is stored but cannot be used, and what nobody has chosen.
namespace {

using namespace ot3::settings;
using ot3::StoredType;
using ot3::test::all_but;
using ot3::test::FlashInMemory;
using ot3::test::kAsTheOriginal;
using ot3::test::kTableOfTheOriginal;

constexpr SettingsDeviations kFixed;

/// One pass that writes what is unsaved.
void save(Settings& settings, FlashInMemory& storage) {
    CHECK(Saver().before_restart(settings, storage, kFixed).none());
}

struct BadEntry {
    Id id;
    ot3::test::MemoryStorage::Entry entry;
};

template <typename Number>
BadEntry number(Id id, Number value) {
    ot3::test::MemoryStorage storage;
    storage.put("x", value);
    return {id, storage.entries["x"]};
}
BadEntry text(Id id, std::string_view value) {
    ot3::test::MemoryStorage storage;
    storage.put_text("x", value);
    return {id, storage.entries["x"]};
}

std::vector<BadEntry> values_that_cannot_be_used() {
    constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
    return {
        number(Id::ChMin, kNan),
        number(Id::PidKp, std::numeric_limits<float>::infinity()),
        number(Id::RoomSpMin, std::uint8_t{31}),
        number(Id::RoomSpMax, std::uint8_t{4}),
        number(Id::RoomSpMax, std::uint8_t{31}),
        number(Id::RoomSpStep, 0.0F),
        number(Id::TempSource, 4),
        number(Id::MemberId, 256),
        number(Id::ModLevel, -1),
        number(Id::OwFaultCntIgn, 11),
        number(Id::IntSensOffs, std::uint8_t{127}),
        number(Id::RoomTempFilter, 0.0F),
        number(Id::RoomTempFilter, 1.5F),
        number(Id::FrostProt, std::uint8_t{2}),
        text(Id::ChMode, "Heat"),
        text(Id::Schedule, R"({"mo":[{"t":"06:00")"),
        text(Id::WebAuthHash, "short"),
        text(Id::BleSensorAddr, "null"),
        text(Id::BleSensorAddr, "a4:c1:38:01:02\n03"),
        // entries of another type
        number(Id::PidKi, 1),
        number(Id::MqttPort, std::uint8_t{5}),
        text(Id::OptStart, "1"),
        number(Id::MqttUser, 5),
        text(Id::MqttIdTopics, "1"),
    };
}

TEST_CASE("A.3: a stored value that cannot be used is named, the default counts, and the entry stays") {
    for (const auto& [id, entry] : values_that_cannot_be_used()) {
        const std::string key(row_of(id).key);
        CAPTURE(key);
        FlashInMemory storage;
        storage.entries[key] = entry;
        Settings settings;
        const std::bitset<kCount> unusable = load_settings(settings, storage, kFixed);
        CHECK(unusable.count() == 1);
        CHECK(unusable[index_of(id)]);
        CHECK(settings.value(id) == row_of(id).standard);
        settings.set<Id::DmRelease>(40.0F);
        save(settings, storage);
        CHECK(storage.entries[key] == entry);

        // Chosen by the user, also the default gets into the storage.
        REQUIRE(settings.set(id, row_of(id).standard));
        save(settings, storage);
        CHECK(storage.entries[key] != entry);
        Settings restarted;
        CHECK(load_settings(restarted, storage, kFixed).none());
        CHECK(restarted.value(id) == row_of(id).standard);
    }
}

TEST_CASE("A.3: without the fix nothing is named, and what the original can read is used") {
    FlashInMemory storage;
    for (const auto& [id, entry] : values_that_cannot_be_used()) {
        storage.entries[std::string(row_of(id).key)] = entry;
    }
    Settings settings;
    CHECK(load_settings(settings, storage, all_but(&SettingsDeviations::stored_values_checked)).none());
    CHECK(settings.get<Id::TempSource>() == 4);
    CHECK(settings.get<Id::ChMode>() == "Heat");
    CHECK_FALSE(settings.get<Id::FrostProt>());
    CHECK(settings.get<Id::RoomTempFilter>() == 1.5F);
}

/// What the original's own requests, backups and MQTT commands can leave behind.
TEST_CASE("decision 59: what is only outside the limits of the page is used, and a start writes nothing") {
    FlashInMemory storage;
    storage.put("mqttIdTopics", std::uint8_t{0});  // the original writes this one at its first start too
    storage.put("RoomSpMin", std::uint8_t{4});
    storage.put("roomSp", 4.5F);
    storage.put("RoomSpStep", 2.0F);
    storage.put("OwFaultThrsh", 15.0F);
    storage.put("HaStatePeriod", std::uint8_t{0});
    storage.put("sensorFailSp", 0.0F);
    storage.put("OutTempSrc", std::uint8_t{3});
    const auto before = storage.entries;
    Settings settings;
    CHECK(load_settings(settings, storage, kFixed).none());
    CHECK(settings.get<Id::RoomSpMin>() == 4);
    CHECK(settings.get<Id::RoomSp>() == 4.5F);
    CHECK(settings.get<Id::RoomSpStep>() == 2.0F);
    CHECK(settings.get<Id::OwFaultThrsh>() == 15.0F);
    CHECK(settings.get<Id::HaStatePeriod>() == 0);
    CHECK(settings.get<Id::SensorFailSp>() == 0.0F);
    save(settings, storage);
    CHECK(storage.entries == before);
}

TEST_CASE("moving in and back with a target outside its limits: another one is in use, the stored one stays") {
    struct Case {
        std::uint8_t lowest;
        std::uint8_t highest;
        float stored_c;
        float used_c;
    };
    for (const Case& now : {Case{25, 18, 21.0F, 21.0F},  // as /save-config of the original accepts it
                            Case{5, 20, 21.0F, 20.0F}, Case{18, 30, 12.0F, 18.0F}, Case{40, 30, 21.0F, 21.0F}}) {
        CAPTURE(now.lowest);
        CAPTURE(now.highest);
        FlashInMemory storage;
        storage.put("mqttIdTopics", std::uint8_t{0});
        storage.put("RoomSpMin", now.lowest);
        storage.put("RoomSpMax", now.highest);
        storage.put("roomSp", now.stored_c);
        const auto before = storage.entries;
        Settings settings;
        CHECK(load_settings(settings, storage, kFixed)[index_of(Id::RoomSp)] == (now.used_c != now.stored_c));
        CHECK(settings.get<Id::RoomSp>() == now.used_c);
        Saver saver;
        for (std::uint32_t now_ms = 0; now_ms <= 10'000; now_ms += 1000) {
            CHECK(saver.pass(settings, storage, now_ms, kFixed).none());
        }
        CHECK(storage.entries == before);
        settings.set<Id::RoomSp>(19.5F);  // chosen by somebody
        save(settings, storage);
        CHECK(storage.number<float>("roomSp") == 19.5F);
    }
}

/// 25 degrees from the original, which has let somebody lower the limit to `highest`.
struct LimitedAtStart {
    explicit LimitedAtStart(std::uint8_t highest) {
        storage.put("mqttIdTopics", std::uint8_t{0});
        storage.put("RoomSpMax", highest);
        storage.put("roomSp", 25.0F);
        CHECK(load_settings(settings, storage, kFixed)[index_of(Id::RoomSp)]);
        CHECK(settings.get<Id::RoomSp>() == static_cast<float>(highest));
    }
    /// The target after a restart.
    float restarted() {
        save(settings, storage);
        Settings other;
        const bool is_named = load_settings(other, storage, kFixed)[index_of(Id::RoomSp)];
        CHECK(is_named == (storage.number<float>("roomSp") != other.get<Id::RoomSp>()));
        return other.get<Id::RoomSp>();
    }

    FlashInMemory storage;
    Settings settings;
};

TEST_CASE("a target that somebody sets is stored, also if the start has already limited the one in use to it") {
    const std::vector<std::function<void(Settings&)>> kWays = {
        [](Settings& settings) { settings.set<Id::RoomSp>(20.0F); },
        [](Settings& settings) { CHECK(restore_backup(settings, R"({"roomSp":20})", kFixed).skipped.none()); },
    };
    for (const auto& set_target : kWays) {
        LimitedAtStart unit(20);
        set_target(unit.settings);
        save(unit.settings, unit.storage);
        CHECK(unit.storage.number<float>("roomSp") == 20.0F);
        CHECK(save_config(unit.settings, R"({"roomSpMax":26})", kFixed).refusal == Refusal::None);
        CHECK(unit.settings.get<Id::RoomSp>() == 20.0F);
        CHECK(unit.restarted() == 20.0F);
    }
    LimitedAtStart unit(21);
    reset_to_defaults(unit.settings);  // 21 with 5 to 30
    CHECK(unit.restarted() == 21.0F);
}

TEST_CASE("a target that the start has limited stays when the limits are changed, but not because of other settings") {
    for (const char* change : {R"({"roomSpMax":26})", R"({"roomSpMin":6})"}) {
        CAPTURE(change);
        LimitedAtStart unit(20);
        CHECK(save_config(unit.settings, change, kFixed).refusal == Refusal::None);
        CHECK(unit.settings.get<Id::RoomSp>() == 20.0F);
        save(unit.settings, unit.storage);
        CHECK(unit.storage.number<float>("roomSp") == 20.0F);
        CHECK(unit.restarted() == 20.0F);
    }
    LimitedAtStart unit(20);
    CHECK(save_config(unit.settings, R"({"roomSpMax":20,"pidKp":15})", kFixed).refusal == Refusal::None);
    CHECK(unit.restarted() == 20.0F);
    CHECK(unit.storage.number<float>("roomSp") == 25.0F);
}

TEST_CASE("a target outside its limits is only named if it is stored") {
    FlashInMemory storage;
    storage.put("RoomSpMax", std::uint8_t{20});
    Settings settings;
    CHECK(load_settings(settings, storage, kFixed).none());
    CHECK(settings.get<Id::RoomSp>() == 20.0F);  // the default is 21
}

TEST_CASE("an entry mqttIdTopics of another type counts as there: the default, and nothing is written") {
    const std::vector<std::function<void(FlashInMemory&)>> kWays = {
        [](FlashInMemory& storage) { storage.put_text("mqttIdTopics", "0"); },
        [](FlashInMemory& storage) { storage.put("mqttIdTopics", std::int32_t{0}); },
        [](FlashInMemory& storage) { storage.put("mqttIdTopics", 0.0F); },
    };
    for (const auto& put : kWays) {
        for (const bool is_fixed : {false, true}) {
            FlashInMemory storage;
            storage.put_text("mqttIp", "10.0.0.2");
            put(storage);
            const auto before = storage.entries;
            Settings settings;
            const auto unusable = load_settings(settings, storage, is_fixed ? kFixed : kAsTheOriginal);
            CHECK(unusable[index_of(Id::MqttIdTopics)] == is_fixed);
            CHECK(settings.get<Id::MqttIdTopics>());
            CHECK(storage.entries == before);
        }
    }
}

TEST_CASE("A.5: an empty text that somebody chose replaces the one that cannot be used") {
    FlashInMemory storage;
    storage.put_text("bleSensorAddr", "null");
    Settings settings;
    CHECK(load_settings(settings, storage, kFixed)[index_of(Id::BleSensorAddr)]);
    CHECK(restore_backup(settings, R"({"bleSensorAddr":""})", kFixed).skipped.none());
    save(settings, storage);
    CHECK(storage.text("bleSensorAddr") == "");
}

TEST_CASE("A.3: every value that a request takes is loaded as it is") {
    Settings settings;
    CHECK(save_config(settings, R"({"roomSpMin":5,"roomSpMax":30,"roomSpStep":0.01,"mqttHaStatePeriod":255,
        "intSensorOffset":-6.3,"extSensorOffset":6.3,"sensorFailureSp":-1,"sensorFaultChangeThreshold":10,
        "sensorFaultCountIgnore":10,"pidKp":0,"pidKi":1e20,"chMin":500,"chMax":-4,"hysteresisTop":50,
        "locationLat":-900,"trimAuth":20,"flowAtDesign":300,"emitExp":-2,
        "frostProt":false,"mqttUser":"","sntpServer1":"x"})",
                      kFixed)
              .not_taken.names()
              .empty());
    FlashInMemory storage;
    save(settings, storage);
    Settings restarted;
    CHECK(load_settings(restarted, storage, kFixed).none());
    for (const Row& row : kTable) {
        CAPTURE(row.key);
        CHECK(restarted.value(row.id) == settings.value(row.id));
    }
}

TEST_CASE("A.5: a PID floor that was never stored is told apart from 0, and 0 can be stored") {
    FlashInMemory storage;
    Settings settings;
    CHECK(load_settings(settings, storage, kFixed).none());
    CHECK(settings.is_unset(Id::PidFloor));
    CHECK(settings.get<Id::PidFloor>() == 0.0F);
    CHECK(settings.revision() == 0);
    CHECK_FALSE(settings.is_unset(Id::BoostDelta));

    CHECK(save_config(settings, R"({"pidFloor":0,"boostDelta":2})", kFixed).refusal == Refusal::None);
    CHECK_FALSE(settings.is_unset(Id::PidFloor));
    save(settings, storage);
    CHECK(storage.ours.entries.size() == 1);
    Settings restarted;
    CHECK(load_settings(restarted, storage, kFixed).none());
    CHECK_FALSE(restarted.is_unset(Id::PidFloor));
}

/// What the original takes for its own keys. A new choice of ours needs a key of its own, never a new value here: the
/// original would find it after the way back.
TEST_CASE("B.2: /save-config looks at the same ranges as in the original") {
    struct Limits {
        Id id;
        float lowest;
        float highest;
    };
    constexpr std::array kLimits = {
        Limits{Id::HaStatePeriod, 1.0F, 255.0F}, Limits{Id::RoomSpMin, 5.0F, 30.0F},
        Limits{Id::RoomSpMax, 5.0F, 30.0F},      Limits{Id::RoomSpStep, 0.01F, 1.0F},
        Limits{Id::OwFaultThrsh, 0.0F, 10.0F},   Limits{Id::OwFaultCntIgn, 0.0F, 10.0F},
    };
    std::size_t limited = 0;
    for (const Row& row : kTableOfTheOriginal) {
        limited += range_of(row.id).has_value() ? 1U : 0U;
    }
    CHECK(limited == kLimits.size());
    for (const Limits& limits : kLimits) {
        CAPTURE(row_of(limits.id).key);
        REQUIRE(range_of(limits.id).has_value());
        CHECK(range_of(limits.id)->lowest == limits.lowest);
        CHECK(range_of(limits.id)->highest == limits.highest);
    }
}

TEST_CASE("B.2: no request brings a value into a key of the original that the next start would not use") {
    const std::vector<std::string> values = {"-1e30", "-7",    "-1",       "0",      "0.001",  "4",    "5.5",
                                             "31",    "101",   "256",      "70000",  "1e39",   "true", "[]",
                                             "\"\"",  "\"5\"", "\"Heat\"", "\"{}\"", "\"on\"", "{}",   "\"null\""};
    std::size_t requests = 0;
    for (const std::string& value : values) {
        CAPTURE(value);
        Settings settings;
        for (const Row& row : kTable) {
            const std::string body = "{\"" + std::string(row.key) + "\":" + value + "}";
            (void)restore_backup(settings, body, kFixed);
            ++requests;
        }
        for (const char* field : {"roomSpMin", "roomSpMax", "roomSpStep", "mqttHaStatePeriod", "intSensorOffset",
                                  "extSensorOffset", "sensorFailureSp", "sensorFaultChangeThreshold",
                                  "sensorFaultCountIgnore", "webAuthPass", "webAuthEn", "chMin", "chMax"}) {
            (void)save_config(settings, "{\"" + std::string(field) + "\":" + value + "}", kFixed);
        }
        (void)save_member_id(settings, "{\"memberId\":" + value + "}", kFixed);
        (void)save_max_modulation(settings, "{\"maxRelModLevel\":" + value + ",\"loopMaxRelModLevel\":true}", kFixed);
        (void)save_sensor_config(settings, "{\"mode\":" + value + "}", kFixed);
        (void)save_schedule(settings, "{\"skd\":" + value + "}", kFixed);
        for (const Row& row : kTableOfTheOriginal) {
            CAPTURE(row.key);
            CHECK(is_usable(row.id, settings.value(row.id), kFixed));
        }
    }
    CHECK(requests == values.size() * kCount);
}

}  // namespace
