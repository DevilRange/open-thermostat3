// B173: the power goes shortly after a hold or a point of the schedule has set another target, or the storage refuses
// something then.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "plan_in_memory.h"
#include "plan_unit.h"
#include "schedule_house.h"
#include "settings_original.h"

namespace {

using namespace ot3::test;
using namespace ot3::schedule;

using Unit = PlanUnit;

constexpr std::int64_t kNine = kMonday + (9 * kHour);
constexpr ScheduleDeviations kOld = all_but(&ScheduleDeviations::target_stored_at_once);

/// What happens before the power goes. The unit has run for a minute with `before` stored.
struct Scene {
    std::string_view name;
    std::int64_t start_s;
    std::function<void(Unit&)> before;
    std::function<void(Unit&)> event;
    State after;
    std::vector<State> or_as_before;  ///< if not all was stored
};

const std::vector<Scene>& scenes() {
    constexpr State kNone{HoldMode::Off, 20.0F};
    constexpr State kAway{HoldMode::Away, 16.0F};
    constexpr State kBoost{HoldMode::Boost, 22.0F};
    static const std::vector<Scene> kScenes = {
        {"away is ended by request",
         kNine,
         [](Unit& unit) { begin(unit, HoldMode::Away); },
         [](Unit& unit) { unit.request(HoldMode::Off); },
         kNone,
         {kAway}},
        {"away comes to its end",
         kNine,
         [](Unit& unit) { begin(unit, HoldMode::Away, 1); },
         [](Unit& /*unit*/) {},
         kNone,
         {}},
        {"a new target ends a boost",
         kNine,
         [](Unit& unit) { begin(unit, HoldMode::Boost); },
         [](Unit& unit) { unit.set_room(24.5F); },
         State{HoldMode::Off, 24.5F},
         {kBoost}},
        {"away begins",
         kNine,
         [](Unit& unit) { unit.set_room(20.0F); },
         [](Unit& unit) { unit.request(HoldMode::Away); },
         kAway,
         {kNone}},
        {"away begins right after a new target",
         kNine,
         [](Unit& unit) { unit.set_room(19.0F); },
         [](Unit& unit) { begin(unit, HoldMode::Away); },
         kAway,
         {kNone, State{HoldMode::Off, 19.0F}}},
        {"boost becomes away",
         kNine,
         [](Unit& unit) { begin(unit, HoldMode::Boost); },
         [](Unit& unit) { unit.request(HoldMode::Away); },
         kAway,
         {kBoost, kNone}},
        {"away gets an end",
         kNine,
         [](Unit& unit) { begin(unit, HoldMode::Away); },
         [](Unit& unit) { unit.request(HoldMode::Away, 60); },
         kAway,
         {}},
        {"the lowest target rises above that of away",
         kNine,
         [](Unit& unit) { begin(unit, HoldMode::Away); },
         [](Unit& unit) { unit.raise_lowest(18); },
         State{HoldMode::Away, 18.0F},
         {kAway, kNone}},
    };
    return kScenes;
}

/// Only with the schedule on.
Scene point_of_schedule() {
    return {"a point of the schedule", kMonday + (6 * kHour) - kMinute - 1, [](Unit& unit) { unit.set_room(16.0F); },
            [](Unit& /*unit*/) {},     State{HoldMode::Off, 21.0F},         {}};
}

/// One way in which not all is stored.
struct Trouble {
    int writes = kNoCut;                ///< the power goes after so many
    std::int64_t seconds = 10;          ///< or after so long
    std::string_view refused_key = "";  ///< the storage does not take this entry
};

/// The event with the trouble; the power comes back 2 minutes later.
State after_trouble(const Scene& scene, const ScheduleDeviations& fixes, const Trouble& trouble,
                    bool schedule_on = true) {
    constexpr std::int64_t kUntilScheduleLooks = 30;
    PlanInMemory flash;
    fill(flash, schedule_on);
    Unit unit(flash, fixes, scene.start_s);
    scene.before(unit);
    unit.run(kMinute - 1);
    unit.cut_after(trouble.writes);
    for (EntriesInMemory* place : {static_cast<EntriesInMemory*>(&flash), static_cast<EntriesInMemory*>(&flash.ours),
                                   static_cast<EntriesInMemory*>(&flash.settings)}) {
        place->broken_keys.emplace(trouble.refused_key);
    }
    scene.event(unit);
    unit.run(trouble.seconds);
    unit.cut_after(0);
    Unit restarted(flash, fixes, unit.clock_s() + (2 * kMinute));
    restarted.run(kUntilScheduleLooks);
    return {restarted.mode(), restarted.target_c()};
}

bool belongs_together(const State& state, const Scene& scene) {
    return state == scene.after || std::ranges::find(scene.or_as_before, state) != scene.or_as_before.end();
}

TEST_CASE("wherever the power goes, a hold and its target belong together, and a point is not missed") {
    constexpr int kMoreThanAll = 20;
    for (int writes = 0; writes <= kMoreThanAll; ++writes) {
        CAPTURE(writes);
        CHECK(after_trouble(point_of_schedule(), {}, {.writes = writes}) == point_of_schedule().after);
        for (const Scene& scene : scenes()) {
            for (const bool schedule_on : {true, false}) {
                CAPTURE(scene.name);
                CAPTURE(schedule_on);
                const State state = after_trouble(scene, {}, {.writes = writes}, schedule_on);
                CHECK(belongs_together(state, scene));
                CHECK((writes < kMoreThanAll || state == scene.after));
            }
        }
    }
}

TEST_CASE("whichever entry the storage refuses, a hold and its target belong together, and a point is not missed") {
    for (const std::string_view key :
         {"mode", "temp", "revert", "until", "start", "pend", "roomSp", "holdLeft", "pointAt", "pointValue"}) {
        CAPTURE(key);
        const Trouble trouble{.refused_key = key};
        CHECK(after_trouble(point_of_schedule(), {}, trouble) == point_of_schedule().after);
        for (const Scene& scene : scenes()) {
            for (const bool schedule_on : {true, false}) {
                CAPTURE(scene.name);
                CAPTURE(schedule_on);
                CHECK(belongs_together(after_trouble(scene, {}, trouble, schedule_on), scene));
            }
        }
    }
}

TEST_CASE("the end of a hold that the storage refused is tried again") {
    PlanInMemory flash;
    fill(flash, false);
    Unit unit(flash, {}, kNine);
    begin(unit, HoldMode::Away);
    unit.run(kMinute);
    flash.broken_keys.insert("mode");
    CHECK(unit.is_stored());
    unit.request(HoldMode::Off);
    unit.run(kMinute);
    CHECK_FALSE(unit.is_stored());
    flash.broken_keys.clear();
    unit.set_room(16.0F);  // by chance that of the hold
    unit.run(kMinute);
    CHECK(flash.number<std::uint8_t>("mode") == static_cast<std::uint8_t>(HoldMode::Away));
    unit.run(15 * kMinute);
    CHECK(flash.number<std::uint8_t>("mode") == static_cast<std::uint8_t>(HoldMode::Off));
    CHECK(flash.settings.number<float>("roomSp") == 16.0F);
    CHECK(unit.is_stored());
}

TEST_CASE("a new hold that the storage refuses is known as not stored until it ends") {
    PlanInMemory flash;
    fill(flash, false);
    Unit unit(flash, {}, kNine);
    flash.broken_keys.insert("until");
    begin(unit, HoldMode::Away);
    unit.run(kMinute);
    CHECK(unit.mode() == HoldMode::Away);
    CHECK_FALSE(unit.is_stored());
    flash.broken_keys.clear();
    unit.request(HoldMode::Off);
    CHECK(unit.is_stored());
}

TEST_CASE("the power goes a few seconds later: without the correction hold and target do not belong together") {
    struct Expected {
        std::size_t scene;
        State old;
    };
    const Trouble cut{.seconds = 3};
    for (const auto& [number, old] : {Expected{0, {HoldMode::Off, 16.0F}}, Expected{1, {HoldMode::Off, 16.0F}},
                                      Expected{2, {HoldMode::Off, 22.0F}}, Expected{3, {HoldMode::Off, 20.0F}},
                                      Expected{5, {HoldMode::Off, 22.0F}}, Expected{7, {HoldMode::Off, 16.0F}}}) {
        const Scene& scene = scenes().at(number);
        CAPTURE(scene.name);
        CHECK(after_trouble(scene, {}, cut) == scene.after);
        CHECK(after_trouble(scene, kOld, cut) == old);
    }
    CHECK(after_trouble(point_of_schedule(), {}, cut) == State{HoldMode::Off, 21.0F});
    CHECK(after_trouble(point_of_schedule(), kOld, cut) == State{HoldMode::Off, 16.0F});
}

std::size_t writes_of(const Scene& scene, const ScheduleDeviations& fixes) {
    PlanInMemory flash;
    fill(flash, true);
    Unit unit(flash, fixes, scene.start_s);
    scene.before(unit);
    unit.run(kMinute - 1);
    const auto count = [&flash] {
        return flash.written.size() + flash.ours.written.size() + flash.settings.written.size();
    };
    const std::size_t before = count();
    scene.event(unit);
    unit.run(10);
    return count() - before;
}

TEST_CASE("storing the target at once costs two more writes for another target of a running hold, else none") {
    CHECK(writes_of(point_of_schedule(), {}) == writes_of(point_of_schedule(), kOld));
    for (const Scene& scene : scenes()) {
        CAPTURE(scene.name);
        const bool is_other_target = scene.or_as_before.size() == 2;
        const bool is_after_new_target = scene.name == "away begins right after a new target";
        const std::size_t more = is_after_new_target ? 1 : is_other_target ? 2 : 0;
        CHECK(writes_of(scene, {}) == writes_of(scene, kOld) + more);
    }
}

TEST_CASE("a dragged dial or many values in a row are stored together") {
    for (const bool in_a_hold : {false, true}) {
        CAPTURE(in_a_hold);
        PlanInMemory flash;
        fill(flash, true);
        Unit unit(flash, {}, kNine);
        unit.set_room(20.0F);
        if (in_a_hold) {
            unit.request(HoldMode::Boost);
        }
        unit.run(kMinute);
        flash.written.clear();
        flash.settings.written.clear();
        float value_c = 21.0F;
        for (int second = 0; second < 4; ++second) {
            for (int change = 0; change < 10; ++change) {
                value_c += 0.1F;
                unit.set_room(value_c);
            }
            unit.run(1);
        }
        unit.run(kMinute);
        CHECK(flash.settings.number<float>("roomSp") == value_c);
        CHECK(flash.settings.written.size() == (in_a_hold ? 2 : 1));  // one with the end of the hold, one after 5 s
        CHECK(std::ranges::count(flash.written, "mode") == (in_a_hold ? 1 : 0));
    }
}

}  // namespace
