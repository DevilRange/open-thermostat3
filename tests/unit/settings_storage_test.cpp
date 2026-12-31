#include "ot3/settings_storage.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "memory_storage.h"
#include "settings_original.h"

namespace {

using namespace ot3::settings;
using ot3::test::FlashInMemory;
using ot3::test::kAsTheOriginal;
using ot3::test::MemoryStorage;

constexpr std::uint32_t kSaveMs = 5000;
constexpr std::uint32_t kMinuteMs = 60'000;
constexpr std::uint32_t kHourMs = 60 * kMinuteMs;

struct Bench {
    /// Passes every 20 ms up to `until_ms`.
    void run(std::uint32_t until_ms) {
        for (; now_ms != until_ms; now_ms += 20) {
            const auto failed_now = saver.pass(settings, storage, now_ms, fixes);
            failed |= failed_now;
            reports += failed_now.any() ? 1 : 0;
        }
    }
    Settings settings;
    FlashInMemory storage;
    Saver saver;
    SettingsDeviations fixes;
    std::uint32_t now_ms = 0;
    std::bitset<kCount> failed;
    int reports = 0;  ///< passes that reported a failed write
};

TEST_CASE("missing entries give the defaults and are not written, except for the topics") {
    Bench bench;
    CHECK(load_settings(bench.settings, bench.storage, {}).none());
    CHECK(bench.settings.get<Id::RoomSp>() == 21.0F);
    CHECK(bench.settings.get<Id::MqttIdTopics>());
    CHECK(bench.storage.written == std::vector<std::string>{"mqttIdTopics"});
    bench.run(20000);
    CHECK(bench.storage.written.size() == 1);
}

TEST_CASE("damaged entries give the default") {
    Bench bench;
    bench.storage.entries["chMin"] = {ot3::StoredType::Blob, std::vector<std::byte>(3)};
    bench.storage.entries["pidKp"] = {ot3::StoredType::Blob, std::vector<std::byte>(8)};
    bench.storage.entries["pidKi"] = {ot3::StoredType::Blob, {}};
    bench.storage.put("mqttPort", std::uint8_t{5});
    bench.storage.put("chMode", 5);
    CHECK(load_settings(bench.settings, bench.storage, {}).count() == 5);
    CHECK(bench.settings.get<Id::ChMin>() == 0.0F);
    CHECK(bench.settings.get<Id::PidKp>() == 30.0F);
    CHECK(bench.settings.get<Id::PidKi>() == 0.01F);
    CHECK(bench.settings.get<Id::MqttPort>() == 1883);
    CHECK(bench.settings.get<Id::ChMode>() == "off");
}

TEST_CASE("the original uses values out of range as they are") {
    Bench bench;
    bench.storage.put("chMin", 500.0F);
    bench.storage.put("roomSp", -3.0F);
    bench.storage.put("legionellaDay", -3);
    bench.storage.put("optStart", std::uint8_t{0});
    bench.storage.put_text("chMode", "nonsense");
    CHECK(load_settings(bench.settings, bench.storage, kAsTheOriginal).none());
    CHECK(bench.settings.get<Id::ChMin>() == 500.0F);
    CHECK(bench.settings.get<Id::RoomSp>() == -3.0F);
    CHECK(bench.settings.get<Id::LegionellaDay>() == -3);
    CHECK_FALSE(bench.settings.get<Id::OptStart>());
    CHECK(bench.settings.get<Id::ChMode>() == "nonsense");
}

TEST_CASE("a text of the greatest length is loaded, all others beside it") {
    Bench bench;
    const std::string schedule = R"({"mo":[],"x":")" + std::string(MemoryStorage::kLongestText - 16, 'x') + "\"}";
    REQUIRE(schedule.size() == MemoryStorage::kLongestText);
    bench.storage.put_text("schedule", schedule);
    bench.storage.put_text("mqttIp", "broker");
    bench.storage.put_text("sntpSrv3", "clock");
    CHECK(load_settings(bench.settings, bench.storage, {}).none());
    CHECK(bench.settings.get<Id::Schedule>() == schedule);
    CHECK(bench.settings.get<Id::MqttIp>() == "broker");
    CHECK(bench.settings.get<Id::SntpSrv3>() == "clock");
    CHECK_FALSE(bench.settings.get<Id::MqttIdTopics>());
}

TEST_CASE("old floor mode becomes CH min, also over a stored CH min") {
    Bench bench;
    bench.storage.put("floorModeTemp", 35.0F);
    bench.storage.put("floorModeHi", 1.0F);
    bench.storage.put("chMin", 20.0F);
    CHECK(load_settings(bench.settings, bench.storage, {}).none());
    CHECK(bench.settings.get<Id::ChMin>() == 35.0F);
    CHECK_FALSE(bench.storage.entries.contains("floorModeTemp"));
    CHECK_FALSE(bench.storage.entries.contains("floorModeHi"));
}

TEST_CASE("old floor mode stays for the next start if CH min cannot be written") {
    Bench bench;
    bench.storage.put("floorModeTemp", 35.0F);
    bench.storage.broken_keys = {"chMin"};
    CHECK(load_settings(bench.settings, bench.storage, {}).none());
    CHECK(bench.storage.entries.contains("floorModeTemp"));
}

TEST_CASE("saved 5 s after the first change, later ones do not move the time") {
    Bench bench;
    bench.settings.set<Id::ChMin>(30.0F);
    bench.run(4000);
    bench.settings.set<Id::ChMin>(35.0F);
    bench.settings.set<Id::ScheduleEn>(true);
    bench.run(5000);
    CHECK(bench.storage.written.empty());
    bench.run(5020);
    CHECK(bench.storage.written == std::vector<std::string>{"chMin", "scheduleEn"});
    CHECK(bench.storage.number<float>("chMin") == 35.0F);
    CHECK(bench.settings.unsaved().none());
    bench.run(20000);
    CHECK(bench.storage.written.size() == 2);
}

TEST_CASE("the delay is right across the wrap of the counter") {
    Bench bench;
    bench.now_ms = std::numeric_limits<std::uint32_t>::max() - 1999;
    bench.settings.set<Id::ChMin>(30.0F);
    bench.run(3000);
    CHECK(bench.storage.written.empty());
    bench.run(3020);
    CHECK(bench.storage.written.size() == 1);
}

/// Changes settings in the middle of a save.
class RestlessStorage final : public ot3::Storage {
public:
    explicit RestlessStorage(Settings& settings) : settings_(settings) {}

    std::optional<std::size_t> read(std::string_view key, ot3::StoredType type, std::span<std::byte> target) override {
        return calm.read(key, type, target);
    }
    bool write(std::string_view key, ot3::StoredType type, std::span<const std::byte> content) override {
        if (key == "pidKp" && !done_) {
            done_ = true;
            settings_.set<Id::ChMin>(41.0F);  // was saved before it
            settings_.set<Id::PidKp>(22.0F);
            settings_.set<Id::RoomSp>(19.0F);
        }
        return calm.write(key, type, content);
    }
    void erase(std::string_view key) override { calm.erase(key); }
    ot3::Presence look_for(std::string_view key) override { return calm.look_for(key); }

    MemoryStorage calm;

private:
    Settings& settings_;
    bool done_ = false;
};

TEST_CASE("settings that change during a save are saved afterwards") {
    Settings settings;
    RestlessStorage storage(settings);
    MemoryStorage ours;
    Saver saver;
    settings.set<Id::ChMin>(40.0F);
    settings.set<Id::PidKp>(21.0F);
    for (std::uint32_t now_ms = 0; now_ms <= 20000; now_ms += 1000) {
        CHECK(saver.pass(settings, {storage, ours}, now_ms, {}).none());
    }
    CHECK(settings.unsaved().none());
    CHECK(storage.calm.number<float>("chMin") == 41.0F);
    CHECK(storage.calm.number<float>("pidKp") == 22.0F);
    CHECK(storage.calm.number<float>("roomSp") == 19.0F);
}

TEST_CASE("in the original a failed write is reported once and counts as saved, others are still saved") {
    Bench bench;
    bench.fixes = kAsTheOriginal;
    bench.storage.broken_keys = {"pidKp"};
    bench.settings.set<Id::PidKp>(20.0F);
    bench.settings.set<Id::PidKi>(0.02F);
    bench.run(20000);
    CHECK(bench.reports == 1);
    CHECK(bench.failed.count() == 1);
    CHECK(bench.failed[index_of(Id::PidKp)]);
    CHECK(bench.storage.written == std::vector<std::string>{"pidKi"});
    CHECK(bench.settings.get<Id::PidKp>() == 20.0F);
    bench.storage.broken_keys.clear();
    bench.settings.set<Id::ChMin>(35.0F);
    bench.run(40000);
    bench.run(2 * kHourMs);
    CHECK(bench.storage.written == std::vector<std::string>{"pidKi", "chMin"});  // no second try for the failed one
    CHECK(bench.reports == 1);
}

TEST_CASE("B165: a schedule that the storage refuses is told and tried once an hour, all others are saved") {
    Bench bench;
    bench.now_ms = std::numeric_limits<std::uint32_t>::max() - kHourMs + 1;  // the counter wraps meanwhile
    const std::uint32_t start_ms = bench.now_ms;
    bench.storage.put_text("schedule", "{}");
    bench.storage.broken_keys = {"schedule"};
    REQUIRE(bench.settings.set(Id::Schedule, R"({"mo":[{"t":"06:00","v":21}]})"));
    bench.settings.set<Id::ChMin>(35.0F);
    bench.run(start_ms + kMinuteMs);
    CHECK(bench.reports == 1);
    CHECK(bench.settings.not_stored().count() == 1);
    CHECK(bench.settings.not_stored()[index_of(Id::Schedule)]);
    CHECK(bench.storage.written == std::vector<std::string>{"chMin"});

    bench.settings.set<Id::PidKp>(21.0F);  // its save is no new try for the schedule
    bench.run(start_ms + kHourMs);
    CHECK(bench.reports == 1);
    CHECK(bench.storage.written == std::vector<std::string>{"chMin", "pidKp"});
    bench.run(start_ms + (3 * kHourMs));
    CHECK(bench.reports == 3);
    CHECK(bench.storage.text("schedule") == "{}");

    SUBCASE("there is space again: the next try stores it") {
        bench.storage.broken_keys.clear();
        bench.run(start_ms + (4 * kHourMs));
        CHECK(bench.reports == 3);
        CHECK(bench.settings.not_stored().none());
        CHECK(bench.storage.text("schedule") == R"({"mo":[{"t":"06:00","v":21}]})");
        const std::size_t written = bench.storage.written.size();
        bench.run(start_ms + (6 * kHourMs));
        CHECK(bench.storage.written.size() == written);
    }
    SUBCASE("a shorter one that fits is saved after 5 s") {
        bench.storage.broken_keys.clear();
        REQUIRE(bench.settings.set(Id::Schedule, "{}"));
        bench.run(start_ms + (3 * kHourMs) + (2 * kSaveMs));
        CHECK(bench.settings.not_stored().none());
        CHECK(bench.storage.written.back() == "schedule");
    }
    SUBCASE("one more try before a restart") {
        bench.storage.broken_keys.clear();
        CHECK(bench.saver.before_restart(bench.settings, bench.storage, {}).none());
        CHECK(bench.settings.not_stored().none());
        CHECK(bench.storage.written.back() == "schedule");
    }
}

TEST_CASE("a stored float that is not finite counts as missing, for every float") {
    constexpr float kInfinity = std::numeric_limits<float>::infinity();
    for (const float stored : {kInfinity, -kInfinity, std::numeric_limits<float>::quiet_NaN()}) {
        Bench bench;
        Settings as_the_original;
        std::size_t floats = 0;
        for (const Row& row : kTable) {
            if (type_of(row.id) == Type::Number) {
                if (is_ours(row.id)) {
                    bench.storage.ours.put(std::string(row.key), stored);
                } else {
                    bench.storage.put(std::string(row.key), stored);
                }
                ++floats;
            }
        }
        REQUIRE(floats == 38);
        CHECK(load_settings(bench.settings, bench.storage, {}).count() == floats);
        CHECK(load_settings(as_the_original, bench.storage, kAsTheOriginal).none());
        for (const Row& row : kTable) {
            CAPTURE(row.key);
            if (type_of(row.id) == Type::Number) {
                CHECK(bench.settings.value(row.id) == row.standard);
                CHECK(std::isfinite(std::get<float>(as_the_original.value(row.id))) == is_ours(row.id));
            }
        }
    }
}

TEST_CASE("in the original a flag is on only if 1 is stored") {
    for (const int number : {0, 1, 2, 7, 255}) {
        CAPTURE(number);
        const auto stored = static_cast<std::uint8_t>(number);
        Bench bench;
        bench.storage.put("optStart", stored);
        bench.storage.put("otPrint", stored);
        CHECK(load_settings(bench.settings, bench.storage, kAsTheOriginal).none());
        CHECK(bench.settings.get<Id::OptStart>() == (stored == 1));
        CHECK(bench.settings.get<Id::OtPrint>() == (stored == 1));
    }
}

TEST_CASE("a text is saved up to its first zero") {
    Bench bench;
    REQUIRE(bench.settings.set(Id::MqttUser, std::string_view("a\0b", 3)));
    bench.run(6000);
    CHECK(bench.settings.get<Id::MqttUser>() == std::string_view("a\0b", 3));
    Settings loaded;
    CHECK(load_settings(loaded, bench.storage, {}).none());
    CHECK(loaded.get<Id::MqttUser>() == "a");
}

TEST_CASE("all types survive saving and loading") {
    Bench bench;
    bench.settings.set<Id::OtPrint>(true);
    bench.settings.set<Id::IntSensOffs>(236);
    bench.settings.set<Id::TzId>(-1);
    bench.settings.set<Id::CurveSlope>(-1.7F);
    REQUIRE(bench.settings.set(Id::MqttPass, "p\u00e4ss"));
    REQUIRE(bench.settings.set(Id::SntpSrv1, ""));
    bench.run(6000);
    Settings loaded;
    CHECK(load_settings(loaded, bench.storage, {}).none());
    for (const Row& row : kTable) {
        CAPTURE(row.key);
        CHECK(loaded.value(row.id) == bench.settings.value(row.id));
    }
}

}  // namespace
