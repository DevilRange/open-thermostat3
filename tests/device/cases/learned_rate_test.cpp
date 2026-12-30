// The learned warm-up rate of the early start on the device: from the schedule through the setting into the flash.
#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <cstdint>

#include "nvs_storage.h"
#include "ot3/settings_requests.h"
#include "plan_part.h"
#include "settings_part.h"
#include "sim/board.h"
#include "sim/kernel.h"
#include "sim/trace.h"

namespace {

using ot3::app::NvsStorage;
using ot3::app::PlanPart;
using ot3::app::SettingsPart;
using ot3::settings::Id;
using ot3::settings::Settings;

constexpr std::int64_t kMinute = 60;
constexpr std::int64_t kHour = 3600;
constexpr std::int64_t kMonday = 1767571200;  // 2026-01-05 00:00 UTC
constexpr const char* kKey = "learnM0";

/// The parts of the application that have to do with it, from one start to the next, with a clock of their own.
class Unit {
public:
    explicit Unit(std::int64_t start_s) : start_s_(start_s) {
        part_.start_flash();
        part_.load();
        plan_.start();
    }

    /// Passes of the main loop until this time of the Monday.
    void run_until(std::int64_t second_of_day, float room_c) {
        for (; start_s_ + uptime_s_ <= kMonday + second_of_day; ++uptime_s_) {
            const auto now_ms = static_cast<std::uint32_t>(uptime_s_ * 1000);
            static_cast<void>(part_.take_changes());
            plan_.pass({.now_ms = now_ms,
                        .unix_s = start_s_ + uptime_s_,
                        .room_c = room_c,
                        .room_known = true,
                        .on_fallback = false,
                        .is_corrected = false,
                        .outside_c = NAN});
            part_.save_if_due(now_ms);
        }
    }

    Settings& settings() { return values_; }
    PlanPart& plan() { return plan_; }
    void switch_off() { part_.save_now(); }

private:
    std::int64_t start_s_;
    std::int64_t uptime_s_ = 0;
    Settings values_;
    std::array<char, NvsStorage::kTextBufferBytes> buffer_{};
    SettingsPart part_{values_, buffer_};
    PlanPart plan_{values_, part_.places(), buffer_};
};

/// On since 05:00, with 18 degrees since the evening before. At 08:00 it has to be 21; the room is 2.5 K colder, and
/// warm at 07:35: 50 minutes since the early start, 20 per kelvin, so the rate is 0.8 x 30 + 0.2 x 20 = 28 (spec
/// 03b, 4.6).
void learn(Unit& unit) {
    Settings& settings = unit.settings();
    REQUIRE(settings.set(Id::ChMode, "heat"));
    REQUIRE(settings.set(Id::Tz, "UTC0"));
    REQUIRE(settings.set(Id::Schedule, R"({"mo":[{"t":"08:00","v":21},{"t":"22:00","v":18}]})"));
    settings.set<Id::ScheduleEn>(true);
    settings.set<Id::OptStart>(true);
    settings.set<Id::MaxPreheatMin>(120);
    unit.run_until((7 * kHour) + (35 * kMinute), 18.5F);
    CHECK(settings.get<Id::RoomSp>() == 21.0F);
    unit.run_until((7 * kHour) + (59 * kMinute), 21.0F);
    CHECK(static_cast<double>(unit.plan().minutes_per_k()) == doctest::Approx(28.0).epsilon(0.01));
}

template <typename Body>
void run_on_a_board(Body body) {
    ot3::sim::Trace trace;
    ot3::sim::Kernel kernel(trace);
    ot3::sim::Board board(kernel);
    bool finished = false;
    kernel.start_main([&] {
        body(board.flash_namespace("ot-thermostat"));
        finished = true;
        kernel.end_task();
    });
    kernel.run_until(1'000);
    CHECK(finished);
}

}  // namespace

TEST_CASE("the learned warm-up rate is in the flash after the hour and in use after a restart, and is written once") {
    run_on_a_board([](auto& flash) {
        {
            Unit unit(kMonday + (5 * kHour));
            learn(unit);
            CHECK_FALSE(flash.contains(kKey));
            unit.run_until((8 * kHour) + kMinute, 21.0F);
            CHECK(flash.contains(kKey));
            const auto stored = flash.at(kKey);
            flash.erase(kKey);  // to see whether it is written again
            unit.run_until((10 * kHour) + kMinute, 21.0F);
            CHECK_FALSE(flash.contains(kKey));
            flash[kKey] = stored;
        }
        Unit unit(kMonday + (12 * kHour));
        CHECK(static_cast<double>(unit.settings().get<Id::LearnM0>()) == doctest::Approx(28.0).epsilon(0.01));
        CHECK(unit.plan().minutes_per_k() == unit.settings().get<Id::LearnM0>());
    });
}

TEST_CASE("after \"Reset learned values\" the warm-up rate is 30, also an hour later and after a restart") {
    run_on_a_board([](auto& flash) {
        {
            Unit unit(kMonday + (5 * kHour));
            learn(unit);
            unit.run_until((8 * kHour) + kMinute, 21.0F);
            REQUIRE(flash.contains(kKey));
            unit.plan().forget_learned_rate();
            unit.run_until((9 * kHour) + kMinute, 21.0F);
            unit.switch_off();
            CHECK(flash.at(kKey).content == ot3::sim::Bytes{0x00, 0x00, 0xF0, 0x41});  // 30.0
        }
        Unit unit(kMonday + (12 * kHour));
        CHECK(unit.settings().get<Id::LearnM0>() == 30.0F);
    });
}

TEST_CASE("B185: a warm-up rate that is reset or restored counts without a restart and outlasts the hourly save") {
    for (const bool is_reset : {true, false}) {
        CAPTURE(is_reset);
        run_on_a_board([&](auto& flash) {
            const float expected = is_reset ? 30.0F : 60.0F;
            {
                Unit unit(kMonday + (5 * kHour));
                learn(unit);
                unit.run_until((8 * kHour) + kMinute, 21.0F);
                REQUIRE(flash.contains(kKey));
                if (is_reset) {  // as for /reset-config and /upload-config
                    ot3::settings::reset_to_defaults(unit.settings());
                } else {
                    CHECK(ot3::settings::restore_backup(unit.settings(), R"({"learnM0":60})", {}).skipped.none());
                }
                unit.run_until((8 * kHour) + (2 * kMinute), 21.0F);
                CHECK(unit.plan().minutes_per_k() == expected);
                unit.run_until((9 * kHour) + (2 * kMinute), 21.0F);
                CHECK(unit.settings().get<Id::LearnM0>() == expected);
            }
            Unit unit(kMonday + (12 * kHour));
            CHECK(unit.settings().get<Id::LearnM0>() == expected);
            CHECK(unit.plan().minutes_per_k() == expected);
        });
    }
}

TEST_CASE("a warm-up rate in the flash that makes no sense: 30 (docs/design-decisions.md, 59)") {
    const std::array<ot3::sim::Bytes, 3> senseless = {{
        {0x00, 0x00, 0xC0, 0x7F},  // not a number
        {0x00, 0x40, 0x1C, 0x46},  // 10000
        {0x00, 0x00, 0x00, 0x00},
    }};
    for (const ot3::sim::Bytes& content : senseless) {
        run_on_a_board([&](auto& flash) {
            flash[kKey] = {.type = 'x', .content = content};
            Unit unit(kMonday);
            CHECK(unit.settings().get<Id::LearnM0>() == 30.0F);
            CHECK(unit.plan().minutes_per_k() == 30.0F);
        });
    }
}
