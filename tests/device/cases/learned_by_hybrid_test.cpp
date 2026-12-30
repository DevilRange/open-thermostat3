// B185: what Hybrid has learned, between its memory and the settings, on the device.
#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string_view>

#include "cases/boiler_bench.h"
#include "learned_settings.h"
#include "nvs_storage.h"
#include "ot3/settings_requests.h"
#include "settings_mapping.h"
#include "settings_part.h"

namespace {

using ot3::app::BoilerInput;
using ot3::device_test::BoilerBench;
using ot3::settings::Id;
using ot3::settings::Settings;

constexpr std::uint32_t kMinuteMs = 60'000;
constexpr std::uint32_t kHourMs = 60 * kMinuteMs;
constexpr std::uint32_t kPassMs = 500;

/// The parts of the application that have to do with it, one hour and a half after a start with what the flash holds,
/// or with learned values at the very first one. The boiler does not burn, so nothing new is learned.
struct Unit {
    explicit Unit(BoilerBench& used, bool first_start = true) : bench(used) {
        if (first_start) {
            REQUIRE(settings.load(Id::LearnFad, 58.0F));
            REQUIRE(settings.load(Id::LearnTflow, 47.0F));
            REQUIRE(settings.load(Id::LearnOpv, 41.0F));
            REQUIRE(settings.load(Id::LearnDemandH, 100.0F));
        }
        part.start_flash();
        part.load();
        bench.part.start(bench.now_ms, {}, ot3::app::learned_values(settings));
        input.orders.revision = 1;
        input.orders.heating.mode = ot3::control::HeatingMode::Heat;
        input.orders.heating.algorithm = ot3::control::Algorithm::Hybrid;
        input.orders.heating.room_setpoint_c = 21.0F;
        input.orders.mode = {.ch_enable = true};
        input.orders.room = {.raw_c = 23.0F, .valid = true};
        input.orders.outside_c = 5.0F;
        run(kHourMs + (30 * kMinuteMs));
    }
    /// The main loop, twice per second, and the OpenTherm task.
    void run(std::uint32_t time_ms) {
        for (const std::uint32_t end_ms = bench.now_ms + time_ms; bench.now_ms < end_ms;) {
            static_cast<void>(learned.pass(part, bench.part));
            input.hybrid.flow_at_design_c = settings.get<Id::FlowAtDesign>();
            bench.part.tell(input);
            bench.work_until(bench.now_ms + kPassMs);
        }
    }
    void restore(std::string_view backup) {
        CHECK(ot3::settings::restore_backup(settings, backup, {}).refusal == ot3::settings::Refusal::None);
    }
    /// The curve is worked out every 10 s.
    float curve_c() {
        run(15'000);
        return bench.part.state().hybrid.curve_c;
    }
    void check_stored(float design_c, float steady_c, float lowest_c, float hours) const {
        CHECK(settings.get<Id::LearnFad>() == design_c);
        CHECK(settings.get<Id::LearnTflow>() == steady_c);
        CHECK(settings.get<Id::LearnOpv>() == lowest_c);
        CHECK(settings.get<Id::LearnDemandH>() == hours);
    }

    BoilerBench& bench;
    Settings settings;
    std::array<char, ot3::app::NvsStorage::kTextBufferBytes> buffer{};
    ot3::app::SettingsPart part{settings, buffer};
    ot3::app::LearnedSettings learned;
    BoilerInput input;
};

void run_unit(const std::function<void(Unit&)>& body) {
    BoilerBench::run({}, [&](BoilerBench& bench) {
        Unit unit(bench);
        unit.check_stored(58.0F, 47.0F, 41.0F, 100.0F);
        body(unit);
    });
}

}  // namespace

TEST_CASE("B185: after a reset of the settings nothing is learned, also after the next saves") {
    run_unit([](Unit& unit) {
        ot3::settings::reset_to_defaults(unit.settings);
        unit.check_stored(0.0F, 0.0F, 0.0F, 0.0F);
        unit.run(2 * kHourMs);
        unit.check_stored(0.0F, 0.0F, 0.0F, 0.0F);
    });
}

TEST_CASE("B185: restored learned values are in use at once and stay") {
    run_unit([](Unit& unit) {
        const float curve_c = unit.bench.part.state().hybrid.curve_c;
        unit.settings.set<Id::LearnFad>(68.0F);
        unit.settings.set<Id::LearnTflow>(50.0F);
        unit.settings.set<Id::LearnOpv>(38.0F);
        unit.settings.set<Id::LearnDemandH>(12.0F);
        unit.run(15'000);  // the curve is worked out every 10 s
        CHECK(unit.bench.part.state().hybrid.curve_c > curve_c + 3.0F);
        unit.run(2 * kHourMs);
        unit.check_stored(68.0F, 50.0F, 38.0F, 12.0F);
    });
}

TEST_CASE("B185: a change just before the hourly save is not overwritten by it, and touches only its own value") {
    run_unit([](Unit& unit) {
        unit.run((30 * kMinuteMs) - 1'000);
        for (int i = 0; i < 6; ++i) {  // before, in and after the pass in which the values of the hour come
            unit.settings.set<Id::LearnFad>(60.0F + static_cast<float>(i));
            unit.run(kPassMs);
        }
        unit.check_stored(65.0F, 47.0F, 41.0F, 100.0F);
        unit.run(kHourMs);
        unit.check_stored(65.0F, 47.0F, 41.0F, 100.0F);
    });
}

TEST_CASE("B185: two changes before the boiler part looks both count") {
    run_unit([](Unit& unit) {
        unit.settings.set<Id::LearnTflow>(50.0F);
        static_cast<void>(unit.learned.pass(unit.part, unit.bench.part));
        unit.settings.set<Id::LearnFad>(62.0F);
        unit.run(2 * kHourMs);
        unit.check_stored(62.0F, 50.0F, 41.0F, 100.0F);
    });
}

TEST_CASE("the hourly save of what was learned is no change from outside") {
    run_unit([](Unit& unit) {
        const std::uint32_t revision = unit.settings.revision();
        unit.bench.part.forget_learned_flow();  // as after an edit of the curve, before the setting is cleared
        unit.run(kHourMs);
        CHECK(unit.settings.revision() == revision);
        CHECK(unit.bench.part.state().learned.after.learned_changes == 0);
    });
}

// Design decision 78.

TEST_CASE("B185: a backup with another flow at the design temperature brings its learned curve with it") {
    run_unit([](Unit& unit) {
        unit.restore(R"({"flowAtDesign":63})");
        const float curve_of_63_c = unit.curve_c();
        unit.restore(R"({"flowAtDesign":55})");
        CHECK(unit.curve_c() < curve_of_63_c - 1.0F);
        unit.restore(R"({"flowAtDesign":60,"learnFad":63})");
        CHECK(unit.curve_c() == curve_of_63_c);
        unit.run(2 * kHourMs);
        CHECK(unit.curve_c() == curve_of_63_c);
        unit.check_stored(63.0F, 47.0F, 41.0F, 100.0F);
        unit.part.save_now();

        Unit restarted(unit.bench, false);
        CHECK(restarted.curve_c() == curve_of_63_c);
        restarted.check_stored(63.0F, 47.0F, 41.0F, 100.0F);
        CHECK(restarted.settings.get<Id::FlowAtDesign>() == 60.0F);
    });
}

TEST_CASE("B185: another flow at the design temperature alone, or with nothing learned, clears the learned curve") {
    for (const std::string_view backup :
         {R"({"flowAtDesign":60})", R"({"flowAtDesign":60,"learnFad":0})", R"({"flowAtDesign":60,"learnFad":"?"})"}) {
        CAPTURE(backup);
        run_unit([&](Unit& unit) {
            unit.restore(backup);
            const float curve_c = unit.curve_c();
            unit.check_stored(0.0F, 47.0F, 41.0F, 100.0F);
            unit.run(2 * kHourMs);
            CHECK(unit.curve_c() == curve_c);
            unit.check_stored(0.0F, 47.0F, 41.0F, 100.0F);
            unit.restore(R"({"learnFad":60})");  // the same curve as without a learned one
            CHECK(unit.curve_c() == curve_c);
        });
    }
}

TEST_CASE("B185: an edit of the curve in the pass of the hourly save, or just beside it, clears the learned curve") {
    for (int pass = 0; pass < 6; ++pass) {
        CAPTURE(pass);
        run_unit([&](Unit& unit) {
            unit.run((30 * kMinuteMs) - 1'000 + (static_cast<std::uint32_t>(pass) * kPassMs));
            unit.settings.set<Id::FlowAtDesign>(60.0F);
            unit.run(2 * kHourMs);
            unit.check_stored(0.0F, 47.0F, 41.0F, 100.0F);
        });
    }
}

// What Hybrid has learned since the last hourly save is not in the settings yet.

constexpr ot3::hybrid::LearnedChanges kLearnedSince{
    .design_flow_c = 64.0F, .steady_flow_c = 49.0F, .lowest_flow_c = 43.0F, .demand_hours = 101.0F};

TEST_CASE("B185: a reset counts also when nothing was in the settings yet") {
    run_unit([](Unit& unit) {
        unit.restore(R"({"learnFad":0,"learnTflow":0,"learnOpv":0,"learnDemandH":0})");
        const float curve_c = unit.curve_c();
        unit.bench.part.take_over_learned(kLearnedSince);
        CHECK(unit.curve_c() > curve_c + 1.0F);
        ot3::settings::reset_to_defaults(unit.settings);
        CHECK(unit.curve_c() == curve_c);
        unit.run(kHourMs);
        unit.check_stored(0.0F, 0.0F, 0.0F, 0.0F);
    });
}

TEST_CASE("B185: a restore of the value that the setting has already counts too, for each value by itself") {
    struct Restore {
        std::string_view backup;
        std::array<float, 4> stored;  ///< an hour later
    };
    for (const auto& [backup, stored] : {
             Restore{R"({"flowAtDesign":55})", {64.0F, 49.0F, 43.0F, 101.0F}},  // brings no learned value
             Restore{R"({"learnFad":58})", {58.0F, 49.0F, 43.0F, 101.0F}},
             Restore{R"({"learnTflow":47})", {64.0F, 47.0F, 43.0F, 101.0F}},
             Restore{R"({"learnOpv":41})", {64.0F, 49.0F, 41.0F, 101.0F}},
             Restore{R"({"learnDemandH":100})", {64.0F, 49.0F, 43.0F, 100.0F}},
         }) {
        CAPTURE(backup);
        run_unit([&](Unit& unit) {
            unit.bench.part.take_over_learned(kLearnedSince);
            unit.run(kMinuteMs);
            unit.check_stored(58.0F, 47.0F, 41.0F, 100.0F);
            unit.restore(backup);
            unit.run(kHourMs);
            unit.check_stored(stored[0], stored[1], stored[2], stored[3]);
        });
    }
}
