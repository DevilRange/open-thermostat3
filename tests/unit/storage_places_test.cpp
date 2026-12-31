#include <doctest/doctest.h>

#include <algorithm>
#include <bitset>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "cut_storage.h"
#include "memory_storage.h"
#include "ot3/our_entries.h"
#include "ot3/settings_backup.h"
#include "ot3/settings_config.h"
#include "ot3/settings_requests.h"
#include "ot3/settings_storage.h"
#include "schedule_house.h"
#include "settings_original.h"

/// F11, B.2: what the original does not know stands in a place of its own.
namespace {

using namespace ot3::settings;
using ot3::Storage;
using ot3::StoredType;
using ot3::test::CutStorage;
using ot3::test::FlashInMemory;
using ot3::test::House;
using ot3::test::kMonday;
using ot3::test::MemoryStorage;

constexpr std::uint32_t kLongEnoughMs = 60000;

std::bitset<kCount> save(Settings& settings, const ot3::StoragePair& storage) {
    Saver saver;
    const auto too_early = saver.pass(settings, storage, 0, {});
    return too_early | saver.pass(settings, storage, kLongEnoughMs, {});
}

/// Another value than the default for every setting of ours.
void change_ours(Settings& settings) {
    settings.set<Id::OpenWindowEn>(false);
    settings.set<Id::BoostDelta>(3.0F);
    settings.set<Id::BoostMinutes>(90);
    settings.set<Id::PidFloor>(37.0F);
    settings.set<Id::SensorFallback>(true);
    settings.set<Id::ExhaustOther>(true);
    settings.set<Id::BurnerProt>(2);
    settings.set<Id::BpRest>(30);
    settings.set<Id::BpLimit>(0.4F);
}

std::size_t count_ours() {
    return static_cast<std::size_t>(std::ranges::count_if(kTable, [](const Row& row) { return is_ours(row.id); }));
}

/// A place that cannot be opened.
class ClosedStorage final : public Storage {
public:
    std::optional<std::size_t> read(std::string_view /*key*/, StoredType /*type*/,
                                    std::span<std::byte> /*target*/) override {
        return std::nullopt;
    }
    bool write(std::string_view /*key*/, StoredType /*type*/, std::span<const std::byte> /*content*/) override {
        return false;
    }
    void erase(std::string_view /*key*/) override {}
    ot3::Presence look_for(std::string_view /*key*/) override { return ot3::Presence::Unknown; }
};

TEST_CASE("each setting is stored in its place and comes back from there") {
    FlashInMemory storage;
    Settings settings;
    change_ours(settings);
    settings.set<Id::ChMin>(35.0F);
    CHECK(save(settings, storage).none());
    CHECK(storage.entries.size() == 1);
    CHECK(storage.ours.entries.size() == count_ours());
    for (const Row& row : kTable) {
        CAPTURE(row.key);
        CHECK(storage.ours.entries.contains(std::string(row.key)) == is_ours(row.id));
    }
    Settings restarted;
    CHECK(load_settings(restarted, storage, {}).none());
    CHECK(ours_in_use(restarted).count() == count_ours());
    CHECK(restarted.get<Id::PidFloor>() == 37.0F);
}

TEST_CASE("schedule and hold write only what the original knows into its place") {
    House house({}, kMonday, R"({"mo":[{"t":"06:00","v":21}]})");
    house.run_until(kMonday + (7 * 3600));
    CHECK(house.request(R"({"mode":"boost","minutes":60})") == Refusal::None);
    house.run(60);
    for (const auto& [key, entry] : house.storage.entries) {
        CAPTURE(key);
        const bool is_known =
            key == "mode" || key == "temp" || key == "revert" || key == "until" || key == "start" || key == "pend";
        CHECK(is_known);
    }
    CHECK(house.storage.ours.entries.size() == 3);
    house.storage.ours.put("roomSensDiff", 1);
    house.storage.ours.put("capOutSeen", 1);
    house.storage.ours.put("pidFloor", 37.0F);
    ot3::erase_our_other_entries(house.storage.ours);
    CHECK(house.storage.ours.entries.size() == 1);
    CHECK(house.storage.ours.entries.contains("pidFloor"));
}

TEST_CASE("our place cannot be opened: defaults, saving fails, the settings of the original go on") {
    MemoryStorage original;
    ClosedStorage closed;
    original.put("chMin", 35.0F);
    Settings settings;
    CHECK(load_settings(settings, {original, closed}, {}).none());
    CHECK(ours_in_use(settings).none());
    CHECK(settings.get<Id::ChMin>() == 35.0F);
    change_ours(settings);
    settings.set<Id::ChMin>(40.0F);
    const std::bitset<kCount> failed = save(settings, {original, closed});
    for (const Row& row : kTable) {
        CAPTURE(row.key);
        CHECK(failed[index_of(row.id)] == is_ours(row.id));
    }
    CHECK(original.number<float>("chMin") == 40.0F);
    CHECK(settings.get<Id::PidFloor>() == 37.0F);  // until the restart

    House house({}, kMonday, "{}");
    ot3::schedule::RoomSchedule room(house.settings, {original, {original, closed}}, {});
    CHECK(room.request({.mode = ot3::schedule::HoldMode::Boost, .temperature_c = {}, .minutes = 60}, house.settings,
                       kMonday) == Refusal::None);
    CHECK(original.number<std::uint8_t>("mode") == 1);
}

TEST_CASE("CH min becomes the PID floor: wherever the power goes, one of both is in force") {
    constexpr int kWrites = 2;
    for (int writes = 0; writes <= kWrites; ++writes) {
        CAPTURE(writes);
        FlashInMemory flash;
        flash.put("chMin", 37.0F);
        Settings settings;
        CHECK(load_settings(settings, flash, {}).none());
        CHECK(save_config(settings, R"({"chMin":0,"pidFloor":37})", {}).refusal == Refusal::None);
        int writes_left = writes;
        CutStorage original(flash, writes_left);
        CutStorage ours(flash.ours, writes_left);
        CHECK(save(settings, {original, ours}).none());
        CHECK(writes_left == writes - kWrites);

        Settings restarted;
        CHECK(load_settings(restarted, flash, {}).none());
        CHECK(std::max(restarted.get<Id::ChMin>(), restarted.get<Id::PidFloor>()) == 37.0F);
        CHECK((restarted.get<Id::ChMin>() == 0.0F) == (writes == kWrites));
        CHECK((restarted.get<Id::PidFloor>() == 0.0F) == (writes == 0));
    }
}

TEST_CASE("CH min becomes the PID floor: as long as the floor cannot be stored, CH min keeps its value there") {
    constexpr std::uint32_t kHourMs = 3'600'000;
    FlashInMemory flash;
    flash.put("chMin", 37.0F);
    flash.ours.broken_keys = {"pidFloor"};
    Settings settings;
    CHECK(load_settings(settings, flash, {}).none());
    CHECK(save_config(settings, R"({"chMin":0,"pidFloor":37,"pidKp":20})", {}).refusal == Refusal::None);
    Saver saver;
    CHECK(saver.pass(settings, flash, 1000, {}).none());
    const std::bitset<kCount> failed = saver.pass(settings, flash, 6000, {});
    CHECK(failed.count() == 2);
    CHECK(failed[index_of(Id::ChMin)]);
    CHECK(settings.not_stored() == failed);
    CHECK(flash.number<float>("chMin") == 37.0F);
    CHECK(flash.number<float>("pidKp") == 20.0F);
    CHECK(settings.get<Id::ChMin>() == 0.0F);  // in use until the restart

    settings.set<Id::ChMin>(30.0F);  // somebody wants both: that is no reason to wait
    CHECK(saver.before_restart(settings, flash, {}).count() == 1);
    CHECK(flash.number<float>("chMin") == 30.0F);
    settings.set<Id::ChMin>(0.0F);
    CHECK(saver.pass(settings, flash, 10'000, {}).none());
    CHECK(saver.pass(settings, flash, 15'000, {}).count() == 1);  // the floor had its try, CH min still waits for it
    CHECK(flash.number<float>("chMin") == 30.0F);

    flash.ours.broken_keys.clear();
    CHECK(saver.pass(settings, flash, 15'000 + kHourMs, {}).none());
    CHECK(flash.ours.number<float>("pidFloor") == 37.0F);
    CHECK(flash.number<float>("chMin") == 0.0F);
    CHECK(settings.not_stored().none());

    flash.ours.broken_keys = {"pidFloor"};  // a reset has no floor to wait for
    settings.set<Id::ChMin>(30.0F);
    CHECK(saver.before_restart(settings, flash, {}).none());
    reset_to_defaults(settings);
    CHECK(saver.before_restart(settings, flash, {})[index_of(Id::PidFloor)]);
    CHECK(flash.number<float>("chMin") == 0.0F);
}

TEST_CASE("a reset covers both places") {
    FlashInMemory storage;
    Settings settings;
    CHECK(load_settings(settings, storage, {}).none());
    change_ours(settings);
    settings.set<Id::ChMin>(35.0F);
    CHECK(save(settings, storage).none());
    reset_to_defaults(settings);
    CHECK(save(settings, storage).none());
    Settings restarted;
    CHECK(load_settings(restarted, storage, {}).none());
    for (const Row& row : kTable) {
        CAPTURE(row.key);
        CHECK(restarted.value(row.id) == row.standard);
    }
}

struct TextOfSink final : TextSink {
    bool put(std::string_view piece) override {
        text += piece;
        return true;
    }
    std::string text;
};

TEST_CASE("the settings file contains both") {
    Settings settings;
    change_ours(settings);
    settings.set<Id::ChMin>(35.0F);
    TextOfSink file;
    REQUIRE(write_backup(settings, file));
    Settings restored;
    CHECK(restore_backup(restored, file.text, {}).skipped.none());
    CHECK(ours_in_use(restored).count() == count_ours());
    CHECK(restored.get<Id::ChMin>() == 35.0F);
}

TEST_CASE("restoring a complete file writes only what differs from the default: the area of the original is small") {
    Settings typical;
    typical.mark_unset(Id::PidFloor);
    typical.set<Id::ChMin>(37.0F);
    typical.set<Id::BoostMinutes>(90);
    REQUIRE(typical.set(Id::MqttIp, "192.0.2.7"));
    REQUIRE(typical.set(Id::Schedule, R"({"mo":[{"t":"06:00","v":21}]})"));
    TextOfSink file;
    REQUIRE(write_backup(typical, file));
    FlashInMemory storage;
    Settings fresh;
    CHECK(load_settings(fresh, storage, {}).none());
    storage.entries.clear();  // the choice of the topics, which the original stores at the first start
    CHECK(restore_backup(fresh, file.text, {}).skipped.none());
    CHECK(save(fresh, storage).none());
    CHECK(storage.entries.size() == 3);
    CHECK(storage.ours.entries.size() == 1);
    CHECK(storage.ours.entries.contains("boostMinutes"));
}

TEST_CASE(
    "the fallback to the built-in sensor: off without an entry, a stored or restored \"on\" stays (decision 88)") {
    FlashInMemory fresh;
    Settings untouched;
    CHECK(load_settings(untouched, fresh, {}).none());
    CHECK_FALSE(untouched.get<Id::SensorFallback>());

    for (const bool stored : {false, true}) {
        CAPTURE(stored);
        FlashInMemory storage;
        storage.ours.put("sensorFallback", static_cast<std::uint8_t>(stored ? 1 : 0));
        Settings settings;
        CHECK(load_settings(settings, storage, {}).none());
        CHECK(settings.get<Id::SensorFallback>() == stored);
        CHECK(ours_in_use(settings)[index_of(Id::SensorFallback)] == stored);
        CHECK(ours_in_use(settings).any() == stored);
        reset_ours(settings);
        CHECK_FALSE(settings.get<Id::SensorFallback>());
    }

    FlashInMemory storage;
    Settings restored;
    CHECK(load_settings(restored, storage, {}).none());
    CHECK(restore_backup(restored, R"({"sensorFallback":true})", {}).skipped.none());
    CHECK(save(restored, storage).none());
    Settings restarted;
    CHECK(load_settings(restarted, storage, {}).none());
    CHECK(restarted.get<Id::SensorFallback>());
}

TEST_CASE("our settings in use can be told and reset, the others stay") {
    Settings settings;
    settings.mark_unset(Id::PidFloor);
    settings.set<Id::ChMin>(35.0F);
    CHECK(ours_in_use(settings).none());
    settings.set<Id::BoostMinutes>(90);
    settings.set<Id::OpenWindowEn>(false);
    const std::bitset<kCount> in_use = ours_in_use(settings);
    CHECK(in_use.count() == 2);
    CHECK(in_use[index_of(Id::BoostMinutes)]);
    CHECK(in_use[index_of(Id::OpenWindowEn)]);
    reset_ours(settings);
    CHECK(ours_in_use(settings).none());
    CHECK(settings.get<Id::BoostMinutes>() == 60);
    CHECK(settings.get<Id::ChMin>() == 35.0F);
    CHECK(settings.is_unset(Id::PidFloor));  // nobody has chosen it
}

}  // namespace
