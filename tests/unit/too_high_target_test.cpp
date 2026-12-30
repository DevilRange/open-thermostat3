#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>

#include "memory_storage.h"
#include "ot3/settings_requests.h"
#include "ot3/settings_storage.h"
#include "plan_unit.h"
#include "schedule_house.h"
#include "settings_original.h"

/// docs/design-decisions.md, 59: a room setpoint above 30 degrees and above the highest limit is not used, neither from
/// the storage nor from a backup nor at the end of a stored hold. Any other one outside the limits goes to the nearer.
namespace {

using namespace ot3::settings;
using ot3::schedule::HoldMode;
using ot3::test::all_but;
using ot3::test::FlashInMemory;
using ot3::test::PlanInMemory;
using ot3::test::PlanUnit;
using ot3::test::State;

constexpr SettingsDeviations kFixed;

void put_limits(ot3::test::EntriesInMemory& storage, std::uint8_t lowest_c, std::uint8_t highest_c) {
    storage.put("RoomSpMin", lowest_c);
    storage.put("RoomSpMax", highest_c);
}

TEST_CASE("59: a stored target: too high is the default, otherwise outside is the nearer limit; the entry stays") {
    struct Case {
        float stored_c;
        std::uint8_t lowest_c;
        std::uint8_t highest_c;
        float in_use_c;
        bool named;
    };
    constexpr float kInfinite = std::numeric_limits<float>::infinity();
    constexpr std::array kCases = {
        Case{31, 5, 30, 21, true},        Case{35, 5, 30, 21, true},
        Case{45, 5, 30, 21, true},        Case{100, 5, 30, 21, true},
        Case{700, 5, 30, 21, true},       Case{1000, 5, 30, 21, true},
        Case{-3, 5, 30, 5, true},         Case{0, 5, 30, 5, true},
        Case{4.9F, 5, 30, 5, true},       Case{-3, 10, 30, 10, true},
        Case{30, 5, 30, 30, false},       Case{28, 5, 25, 25, true},
        Case{30, 5, 25, 25, true},        Case{45, 5, 18, 18, true},
        Case{45, 22, 30, 22, true},       Case{45, 25, 18, 21, true},  // the wrong way round
        Case{kInfinite, 5, 30, 21, true}, Case{std::numeric_limits<float>::quiet_NaN(), 5, 30, 21, true},
    };
    for (const Case& now : kCases) {
        CAPTURE(now.stored_c);
        CAPTURE(now.highest_c);
        FlashInMemory storage;
        storage.put("roomSp", now.stored_c);
        put_limits(storage, now.lowest_c, now.highest_c);
        storage.put("mqttIdTopics", std::uint8_t{1});  // the first start chooses it
        const auto before = storage.entries;
        Settings settings;
        const auto unusable = load_settings(settings, storage, kFixed);
        CHECK(settings.get<Id::RoomSp>() == now.in_use_c);
        CHECK(unusable[index_of(Id::RoomSp)] == now.named);
        CHECK(unusable.count() == (now.named ? 1 : 0));
        CHECK(settings.unsaved()[index_of(Id::RoomSp)] == false);
        settings.set<Id::DmRelease>(40.0F);
        CHECK(Saver().before_restart(settings, storage, kFixed).none());
        CHECK(storage.entries["roomSp"] == before.at("roomSp"));
    }
}

TEST_CASE("59: a stored highest limit above 30 counts as 30, for the stored target too; both entries stay") {
    struct Case {
        std::uint8_t highest_c;
        float stored_c;
        float in_use_c;
    };
    for (const Case& now : {Case{255, 200, 21}, Case{255, 28, 28}, Case{40, 35, 21}, Case{31, 30.5F, 21}}) {
        CAPTURE(now.highest_c);
        CAPTURE(now.stored_c);
        FlashInMemory storage;
        storage.put("roomSp", now.stored_c);
        storage.put("RoomSpMax", now.highest_c);
        storage.put("mqttIdTopics", std::uint8_t{1});  // the first start chooses it
        const auto before = storage.entries;
        Settings settings;
        const auto unusable = load_settings(settings, storage, kFixed);
        CHECK(settings.get<Id::RoomSpMax>() == 30);
        CHECK(settings.get<Id::RoomSp>() == now.in_use_c);
        CHECK(unusable[index_of(Id::RoomSpMax)]);
        CHECK(unusable[index_of(Id::RoomSp)] == (now.in_use_c != now.stored_c));
        CHECK(Saver().before_restart(settings, storage, kFixed).none());
        CHECK(storage.entries == before);
    }
}

TEST_CASE("59: a schedule point above 30 gives 21, up to 30 the limits count as before") {
    struct Case {
        float point_c;
        std::uint8_t lowest_c;
        std::uint8_t highest_c;
        float used_c;
    };
    using ot3::test::kHour;
    constexpr std::int64_t kFive = ot3::test::kMonday + (5 * kHour);
    for (const Case& now : {
             Case{1000.0F, 5, 30, 21.0F},
             Case{30.5F, 5, 30, 21.0F},
             Case{30.0F, 5, 30, 30.0F},
             Case{28.0F, 5, 25, 25.0F},
             Case{1000.0F, 5, 20, 20.0F},   // the default is limited too
             Case{1000.0F, 23, 30, 23.0F},  // from below as well
             Case{1000.0F, 5, 255, 21.0F},  // the stored highest limit is damaged and counts as 30
             Case{-3.0F, 5, 30, 5.0F},
         }) {
        CAPTURE(now.point_c);
        CAPTURE(now.highest_c);
        const std::string week = R"({"mo":[{"t":"06:00","v":)" + std::to_string(now.point_c) + "}]}";
        ot3::test::House house({}, kFive, week);
        FlashInMemory storage;
        storage.put("RoomSpMin", now.lowest_c);
        storage.put("RoomSpMax", now.highest_c);
        CHECK(load_settings(house.settings, storage, kFixed)[index_of(Id::RoomSpMax)] == (now.highest_c == 255));
        house.run(ot3::test::kMinute);
        CHECK(house.next_point().point.value_c == now.used_c);  // what page and screen show before it
        house.run(2 * kHour);
        CHECK(house.room_setpoint() == now.used_c);
        CHECK(house.settings.get<Id::Schedule>() == week);  // the schedule itself stays
    }
}

TEST_CASE("59: an early start for a point of 1000 begins as for one of 21, and once") {
    using ot3::test::kHour;
    using ot3::test::kMinute;
    const auto begin_of = [](const char* week) {
        ot3::test::House house({}, ot3::test::kMonday + (5 * kHour), week);
        house.settings.set<Id::OptStart>(true);
        house.room_c = 19.0F;
        house.run(kMinute);  // the point of midnight
        std::int64_t minutes = 0;
        while (house.room_setpoint() < 21.0F && minutes < 240) {
            house.run(kMinute);
            ++minutes;
        }
        house.run(20 * kMinute);
        CHECK(house.room_setpoint() == 21.0F);
        return minutes;
    };
    const std::int64_t usual = begin_of(R"({"mo":[{"t":"00:00","v":18},{"t":"08:00","v":21}]})");
    CHECK(usual < 175);  // before 08:00
    CHECK(begin_of(R"({"mo":[{"t":"00:00","v":18},{"t":"08:00","v":1000}]})") == usual);
}

TEST_CASE("59: without its switch a stored target that is too high goes to the limit, without both it is used") {
    FlashInMemory storage;
    storage.put("roomSp", 1000.0F);
    const auto loaded_c = [&](const SettingsDeviations& fixes) {
        Settings settings;
        static_cast<void>(load_settings(settings, storage, fixes));
        return settings.get<Id::RoomSp>();
    };
    CHECK(loaded_c(all_but(&SettingsDeviations::stored_values_checked)) == 30.0F);
    CHECK(loaded_c(all_but(&SettingsDeviations::setpoint_follows_limits)) == 21.0F);
    CHECK(loaded_c(ot3::test::kAsTheOriginal) == 1000.0F);
}

TEST_CASE("59: a backup with a target that is too high for the limits after it is refused, and the target stays") {
    struct Case {
        const char* backup;
        float target_c;
        bool skipped;
    };
    constexpr std::array kCases = {
        Case{R"({"roomSp":45})", 20, true},
        Case{R"({"roomSp":45,"RoomSpMax":25})", 20, true},
        Case{R"({"roomSp":45,"RoomSpMax":18})", 18, true},
        Case{R"({"roomSp":28,"RoomSpMax":25})", 25, false},
        Case{R"({"roomSp":-3})", 5, false},
        Case{R"({"roomSp":30})", 30, false},
    };
    for (const Case& now : kCases) {
        CAPTURE(now.backup);
        Settings settings;
        settings.set<Id::RoomSp>(20.0F);
        const RestoreOutcome outcome = restore_backup(settings, now.backup, kFixed);
        CHECK(settings.get<Id::RoomSp>() == now.target_c);
        CHECK(outcome.skipped[index_of(Id::RoomSp)] == now.skipped);
        CHECK(outcome.skipped.count() == (now.skipped ? 1 : 0));
        FlashInMemory storage;
        CHECK(Saver().before_restart(settings, storage, kFixed).none());
        Settings restarted;
        CHECK(load_settings(restarted, storage, kFixed).none());
        CHECK(restarted.get<Id::RoomSp>() == now.target_c);
    }
}

TEST_CASE("59: a backup with a highest limit above 30 leaves the old one, and its target has to fit to that") {
    struct Case {
        const char* backup;
        float target_c;
        bool skipped;
    };
    for (const Case& now :
         {Case{R"({"roomSp":35,"RoomSpMax":40})", 20, true}, Case{R"({"RoomSpMax":31,"roomSp":31})", 20, true},
          Case{R"({"roomSp":28,"RoomSpMax":255})", 28, false}}) {
        CAPTURE(now.backup);
        Settings settings;
        settings.set<Id::RoomSp>(20.0F);
        const RestoreOutcome outcome = restore_backup(settings, now.backup, kFixed);
        CHECK(outcome.skipped[index_of(Id::RoomSpMax)]);
        CHECK(outcome.skipped[index_of(Id::RoomSp)] == now.skipped);
        CHECK(settings.get<Id::RoomSpMax>() == 30);
        CHECK(settings.get<Id::RoomSp>() == now.target_c);
    }
}

TEST_CASE("59: the highest limit after a restore counts, also if the one in the backup was refused") {
    Settings settings;
    settings.set<Id::RoomSpMax>(40);
    const RestoreOutcome outcome = restore_backup(settings, R"({"roomSp":35,"RoomSpMin":28,"RoomSpMax":25})", kFixed);
    CHECK(outcome.skipped[index_of(Id::RoomSpMax)]);
    CHECK_FALSE(outcome.skipped[index_of(Id::RoomSp)]);
    CHECK(settings.get<Id::RoomSp>() == 35.0F);
}

TEST_CASE("59: a target that was possible before the restore, but not with its highest limit, leaves no trace") {
    Settings settings;
    settings.set<Id::RoomSpMax>(40);
    settings.set<Id::RoomSp>(20.0F);
    const RestoreOutcome outcome = restore_backup(settings, R"({"roomSp":35,"RoomSpMax":25})", kFixed);
    CHECK(outcome.skipped[index_of(Id::RoomSp)]);
    CHECK(settings.get<Id::RoomSpMax>() == 25);
    CHECK(settings.get<Id::RoomSp>() == 20.0F);
}

TEST_CASE("59: without its switch a restored target that is too high goes to the limit") {
    Settings settings;
    constexpr SettingsDeviations kOld = all_but(&SettingsDeviations::senseless_refused);
    CHECK(restore_backup(settings, R"({"roomSp":45})", kOld).skipped.none());
    CHECK(settings.get<Id::RoomSp>() == 30.0F);
}

/// A hold as the original has stored it, without an end if `until_s` is 0.
void put_hold(PlanInMemory& flash, float target_c, float hold_c, float previous_c, std::int64_t until_s = 0) {
    ot3::test::fill(flash, false);
    flash.settings.put("roomSp", target_c);
    flash.put("mode", static_cast<std::uint8_t>(HoldMode::Away));
    flash.put("temp", hold_c);
    flash.put("revert", previous_c);
    flash.put("until", until_s);
    flash.put("start", ot3::test::kMonday);
}

TEST_CASE("59: a stored hold puts back the default instead of a target that is too high, limited like any other") {
    struct Case {
        float previous_c;
        std::uint8_t highest_c;
        float after_c;
    };
    for (const Case& now : {Case{1000, 30, 21}, Case{31, 30, 21}, Case{1000, 25, 21}, Case{28, 25, 25}, Case{-3, 30, 5},
                            Case{18, 30, 18}}) {
        CAPTURE(now.previous_c);
        PlanInMemory flash;
        put_hold(flash, 22.0F, 22.0F, now.previous_c, ot3::test::kMonday + 600);
        put_limits(flash.settings, 5, now.highest_c);
        PlanUnit unit(flash, {}, ot3::test::kMonday + 300);
        unit.run(60);
        CHECK(State{unit.mode(), unit.target_c()} == State{HoldMode::Away, 22.0F});
        unit.run(600);
        CHECK(State{unit.mode(), unit.target_c()} == State{HoldMode::Off, now.after_c});
    }
}

TEST_CASE("59: a stored hold tells whether the target from before it cannot be used") {
    struct Case {
        HoldMode mode;
        std::optional<float> previous_c;
        bool unusable;
    };
    constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
    for (const Case& now :
         {Case{HoldMode::Away, 1000.0F, true}, Case{HoldMode::Away, 30.5F, true}, Case{HoldMode::Away, kNan, true},
          Case{HoldMode::Away, 30.0F, false}, Case{HoldMode::Away, -3.0F, false},  // the nearer limit at its end
          Case{HoldMode::Away, std::nullopt, false}, Case{HoldMode::Off, 1000.0F, false}}) {
        CAPTURE(now.previous_c.value_or(0.0F));
        PlanInMemory flash;
        put_hold(flash, 22.0F, 22.0F, now.previous_c.value_or(0.0F));
        flash.put("mode", static_cast<std::uint8_t>(now.mode));
        if (!now.previous_c.has_value()) {
            flash.erase("revert");
        }
        const Settings settings;
        ot3::schedule::Hold hold({});
        hold.load(settings, flash);
        CHECK(hold.is_previous_unusable() == now.unusable);
    }
}

TEST_CASE("59: a stored hold and its target are both too high: the hold ends in the first pass with the default") {
    PlanInMemory flash;
    put_hold(flash, 45.0F, 45.0F, 20.0F);
    PlanUnit unit(flash, {}, ot3::test::kMonday + 300);
    unit.run(1);
    CHECK(State{unit.mode(), unit.target_c()} == State{HoldMode::Off, 21.0F});
}

TEST_CASE("a point of 45 missed before a hold gives 21 at its end, with a restart during the hold or without") {
    for (const bool restarts : {false, true}) {
        CAPTURE(restarts);
        PlanInMemory flash;
        ot3::test::fill(flash, true);
        PlanUnit unit(flash, {}, ot3::test::kMonday + (9 * ot3::test::kHour));
        unit.request(HoldMode::Away, 60);
        unit.set_schedule(R"({"mo":[{"t":"08:30","v":45}]})");  // it counts since 8:30
        unit.run(10 * ot3::test::kMinute);
        CHECK(State{unit.mode(), unit.target_c()} == State{HoldMode::Away, 16.0F});
        CHECK(flash.number<float>("revert") == 21.0F);
        PlanUnit restarted(flash, {}, unit.clock_s());
        PlanUnit& last = restarts ? restarted : unit;
        last.run(ot3::test::kHour);
        CHECK(State{last.mode(), last.target_c()} == State{HoldMode::Off, 21.0F});
    }
}

TEST_CASE("a point of 45 that comes during a hold gives 21 at its end") {
    ot3::test::House house({}, ot3::test::kMonday + (7 * ot3::test::kHour), R"({"mo":[{"t":"07:30","v":45}]})");
    REQUIRE(house.request(R"({"mode":"away","minutes":60})") == Refusal::None);
    house.run(ot3::test::kHour - ot3::test::kMinute);
    CHECK(house.room_setpoint() == 16.0F);
    house.run(2 * ot3::test::kMinute);
    CHECK(house.hold().mode() == HoldMode::Off);
    CHECK(house.room_setpoint() == 21.0F);
}

TEST_CASE("the table of spec 03b, 4.5: a stored hold and target with other limits, after 30 s") {
    struct Case {
        float target_c;
        float hold_c;
        std::uint8_t lowest_c;
        std::uint8_t highest_c;
        const char* mode;
        State after;
    };
    constexpr std::array kCases = {
        Case{25, 22, 5, 22, "heat", {HoldMode::Away, 22}}, Case{21, 19, 10, 30, "heat", {HoldMode::Off, 21}},
        Case{25, 25, 5, 20, "heat", {HoldMode::Away, 20}}, Case{25, 27, 5, 20, "heat", {HoldMode::Away, 20}},
        Case{8, 6, 10, 30, "heat", {HoldMode::Away, 10}},  Case{25, 22, 5, 22, "off", {HoldMode::Away, 22}},
    };
    for (const Case& now : kCases) {
        CAPTURE(now.target_c);
        CAPTURE(now.hold_c);
        CAPTURE(now.mode);
        PlanInMemory flash;
        put_hold(flash, now.target_c, now.hold_c, now.target_c);
        put_limits(flash.settings, now.lowest_c, now.highest_c);
        flash.settings.put_text("chMode", now.mode);
        PlanUnit unit(flash, {}, ot3::test::kMonday + 300);
        unit.run(30);
        CHECK(State{unit.mode(), unit.target_c()} == now.after);
    }
}

}  // namespace
