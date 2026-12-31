// The PID's values for a thermostat that nobody has heated with yet, and after a reset (docs/design-decisions.md, 89).
#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "cut_storage.h"
#include "full_storage.h"
#include "memory_storage.h"
#include "ot3/settings_requests.h"
#include "ot3/settings_storage.h"

namespace {

using namespace ot3::settings;
using ot3::test::CutStorage;
using ot3::test::EntriesInMemory;
using ot3::test::FlashInMemory;
using ot3::test::FullStorage;
using ot3::test::MemoryStorage;

constexpr std::array kSigns = {
    Id::ChMode, Id::HeatingAlgo, Id::PidKp, Id::PidKi, Id::ChMin, Id::ChLimit, Id::PidFloor, Id::Schedule,
};

struct Pid {
    float kp;
    float ki;
    float floor_c;
    bool operator==(const Pid&) const = default;
};
constexpr Pid kAsNew{20.0F, 0.005F, 25.0F};
constexpr Pid kAsOriginal{30.0F, 0.01F, 0.0F};

Pid pid_of(const Settings& settings) {
    return {settings.get<Id::PidKp>(), settings.get<Id::PidKi>(), settings.get<Id::PidFloor>()};
}

/// What the device does at a start (app/settings_part.cpp).
void start(Settings& settings, const ot3::StoragePair& storage) {
    static_cast<void>(load_settings(settings, storage, {}));
    if (has_never_heated(storage)) {
        set_start_values(settings);
    }
}

void save(Settings& settings, const ot3::StoragePair& storage) {
    Saver saver;
    static_cast<void>(saver.before_restart(settings, storage, {}));
}

EntriesInMemory& place_of(Id id, FlashInMemory& storage) {
    return is_ours(id) ? static_cast<EntriesInMemory&>(storage.ours) : storage;
}

TEST_CASE("a thermostat that has never heated gets the start values, stores them once and keeps them") {
    FlashInMemory storage;
    storage.put("mqttIdTopics", std::uint8_t{1});  // from an earlier start, like the name of the network
    storage.put_text("tz", "UTC0");
    Settings settings;
    start(settings, storage);
    CHECK(pid_of(settings) == kAsNew);
    CHECK_FALSE(settings.is_unset(Id::PidFloor));  // so the page does not ask about CH min
    storage.written.clear();
    save(settings, storage);
    CHECK(storage.written == std::vector<std::string>{"pidKi", "pidKp"});
    CHECK(storage.ours.written == std::vector<std::string>{"pidFloor"});

    Settings again;
    start(again, storage);
    CHECK(pid_of(again) == kAsNew);
    CHECK(again.unsaved().none());
    CHECK_FALSE(has_never_heated(storage));
}

TEST_CASE("each of the eight entries alone keeps the start values away, also one that cannot be used or read") {
    for (const Id id : kSigns) {
        const std::string key(row_of(id).key);
        CAPTURE(key);
        FlashInMemory storage;
        place_of(id, storage).put(key, std::int64_t{1});  // a type that none of them has
        CHECK_FALSE(has_never_heated(storage));
        Settings settings;
        start(settings, storage);
        CHECK(pid_of(settings) == kAsOriginal);
        CHECK(settings.unsaved().none());

        FlashInMemory faulty;
        place_of(id, faulty).unreadable_keys = {key};
        CHECK_FALSE(has_never_heated(faulty));
        Settings meanwhile;
        start(meanwhile, faulty);
        CHECK(pid_of(meanwhile) == kAsOriginal);
        CHECK(meanwhile.unsaved().none());  // nothing is written that would stay after the fault
    }
    CHECK(has_never_heated(FlashInMemory()));
}

TEST_CASE("whoever has heated keeps the values, stored or not, with the original, 0.9.0 and 1.0.0") {
    FlashInMemory untouched;  // only the mode: everything else has its default
    untouched.put_text("chMode", "off");
    FlashInMemory chosen;
    chosen.put_text("chMode", "heat");
    chosen.put("pidKp", 15.0F);
    chosen.put("pidKi", 0.008F);
    chosen.ours.put("pidFloor", 38.0F);
    const auto pid_after_start = [](FlashInMemory& storage) {
        Settings settings;
        start(settings, storage);
        CHECK(settings.unsaved().none());
        return pid_of(settings);
    };
    CHECK(pid_after_start(untouched) == kAsOriginal);
    CHECK(pid_after_start(chosen) == Pid{15.0F, 0.008F, 38.0F});
}

TEST_CASE("whoever has heated with every default and switches off in a full storage keeps the values too") {
    FullStorage storage;
    storage.free_places = 1000;
    storage.put_text("chMode", "heat");
    storage.put_text("schedule", R"({"mo":[{"t":"06:30","v":21}]})");  // stands for the long one that has filled it
    storage.free_places = 0;
    MemoryStorage ours;
    Settings settings;
    start(settings, {storage, ours});
    CHECK(settings.set(Id::ChMode, "off"));
    save(settings, {storage, ours});
    CHECK_FALSE(storage.text("chMode").has_value());  // no place for "off": the entry is erased, which means the same
    Settings restarted;
    start(restarted, {storage, ours});
    CHECK(pid_of(restarted) == kAsOriginal);
}

TEST_CASE("a power cut while the start values are stored leaves values that are safe, each old or new") {
    constexpr int kWrites = 3;
    for (int writes = 0; writes <= kWrites; ++writes) {
        CAPTURE(writes);
        FlashInMemory storage;
        int left = writes;
        CutStorage original(storage, left);
        CutStorage ours(storage.ours, left);
        Settings settings;
        start(settings, {original, ours});
        save(settings, {original, ours});
        Settings restarted;
        start(restarted, storage);
        const Pid found = pid_of(restarted);
        if (writes == 0 || writes == kWrites) {
            CHECK(found == kAsNew);  // nothing stored: still as new
        } else {
            CHECK(found.floor_c == kStartFloorC);  // the first to be stored
            CHECK((found.kp == kAsNew.kp || found.kp == kAsOriginal.kp));
            CHECK((found.ki == kAsNew.ki || found.ki == kAsOriginal.ki));
        }
    }
}

TEST_CASE("a reset gives the start values, without a place for the floor all three are the original's") {
    for (const bool ours_are_stored : {true, false}) {
        Settings settings;
        settings.set<Id::PidKp>(90.0F);
        settings.set<Id::PidFloor>(38.0F);
        settings.set<Id::ChMin>(40.0F);
        reset_as_new(settings, ours_are_stored);
        CHECK(pid_of(settings) == (ours_are_stored ? kAsNew : kAsOriginal));
        CHECK(settings.get<Id::ChMin>() == 0.0F);
    }
}

TEST_CASE("a reset leaves no old Kp and Ki, however full the storage is") {
    for (const int free : {0, 1, 3, 1000}) {
        CAPTURE(free);
        FullStorage storage;
        storage.free_places = 1000;
        MemoryStorage ours;
        Settings settings;
        settings.set<Id::PidKp>(90.0F);
        settings.set<Id::PidKi>(0.5F);
        settings.set<Id::ChMin>(40.0F);
        settings.set<Id::ChLimit>(60.0F);
        settings.set<Id::RoomSp>(23.0F);
        CHECK(settings.set(Id::ChMode, "heat"));
        save(settings, {storage, ours});
        storage.free_places = free;
        reset_as_new(settings, true);
        save(settings, {storage, ours});
        Settings restarted;
        start(restarted, {storage, ours});
        CHECK(pid_of(restarted) == kAsNew);
    }
}

TEST_CASE("Kp and Ki of a reset wait until the schedule has made room") {
    FullStorage storage;
    storage.free_places = 1000;
    storage.put("pidKp", 90.0F);
    storage.put("pidKi", 0.5F);
    storage.put_text("schedule", R"({"mo":[{"t":"06:30","v":21},{"t":"08:00","v":17},{"t":"16:30","v":21.5}]})");
    storage.free_places = 0;
    MemoryStorage ours;
    Settings settings;
    start(settings, {storage, ours});
    CHECK(settings.get<Id::PidKp>() == 90.0F);
    reset_as_new(settings, true);
    save(settings, {storage, ours});
    Settings restarted;
    start(restarted, {storage, ours});
    CHECK(pid_of(restarted) == kAsNew);
}

TEST_CASE("a settings file without a PID floor means none, one with a floor keeps its own") {
    Settings settings;
    set_start_values(settings);
    CHECK(restore_backup(settings, R"({"chMode":"heat","pidKp":30,"pidKi":0.01,"chMin":37})", {}).refusal ==
          Refusal::None);
    CHECK(pid_of(settings) == kAsOriginal);
    CHECK(settings.is_unset(Id::PidFloor));             // the page may ask whether CH min was the floor
    CHECK(settings.unsaved()[index_of(Id::PidFloor)]);  // and 25 does not come back with the next start

    CHECK(restore_backup(settings, R"({"pidKp":20,"pidKi":0.008,"pidFloor":38})", {}).refusal == Refusal::None);
    CHECK(pid_of(settings) == Pid{20.0F, 0.008F, 38.0F});
}

TEST_CASE("a single setting, as the console sends it, leaves the PID floor alone") {
    for (const std::string_view text : {R"({"pidKp":15})", R"({"pidKi":0.004})", R"({"chMin":30})"}) {
        CAPTURE(text);
        Settings settings;
        settings.set<Id::PidFloor>(38.0F);
        CHECK(restore_backup(settings, text, {}).refusal == Refusal::None);
        CHECK(settings.get<Id::PidFloor>() == 38.0F);
    }
}

TEST_CASE("the floor that nobody has chosen is not told after a visit to the original, and a reset of ours keeps it") {
    Settings settings;
    set_start_values(settings);
    CHECK(ours_in_use(settings).none());
    settings.set<Id::BoostDelta>(3.0F);
    CHECK(ours_in_use(settings).count() == 1);
    reset_ours(settings);
    CHECK(pid_of(settings) == kAsNew);
    settings.set<Id::PidFloor>(24.5F);
    CHECK(ours_in_use(settings)[index_of(Id::PidFloor)]);
}

}  // namespace
