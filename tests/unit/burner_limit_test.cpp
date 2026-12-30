// F05, burner protection: the hard limit and the table "It steps aside". Every expected value is from
// docs/features/F05-burner-protection.md.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <limits>
#include <random>
#include <vector>

#include "burner_rig.h"

namespace {

using namespace ot3::control;
using namespace ot3::test;

constexpr float kNan = std::numeric_limits<float>::quiet_NaN();
constexpr float kInfinity = std::numeric_limits<float>::infinity();

/// The hard limit with rules that are broken: they always want to hold back.
struct BrokenRules {
    HoldLimit limit;
    bool heat_wanted = true;
    bool is_too_cool = false;
    bool steps_aside = false;  ///< a line of the table applies, so the rules are not asked

    bool step(std::uint32_t step_ms = 1000) {
        limit.count_down(step_ms);
        return limit.allows({.step_ms = step_ms,
                             .heat_wanted = heat_wanted,
                             .wants_hold = heat_wanted && !steps_aside,
                             .is_too_cool = is_too_cool});
    }
    int run(int seconds) {
        int held_s = 0;
        for (int second = 0; second < seconds; ++second) {
            held_s += step() ? 1 : 0;
        }
        return held_s;
    }
    /// Seconds until heat is held back again, or let through again.
    int until(bool held) {
        int seconds = 0;
        while (step() != held) {
            ++seconds;
            REQUIRE(seconds < 100'000);
        }
        return seconds;
    }
};

TEST_CASE("F05 hard limit: 60 minutes held back, then 10 minutes of free heat, again and again") {
    BrokenRules rules;
    CHECK(rules.until(false) == 3600);
    CHECK(rules.limit.aside() == AsideCase::TimeLimit);
    for (int round = 0; round < 5; ++round) {
        CHECK(rules.until(true) == 599);  // with the pass that let heat through: 600 s
        CHECK(rules.limit.aside() == AsideCase::None);
        CHECK(rules.until(false) == 3599);
    }
}

TEST_CASE("F05 hard limit: 3 minutes in a room that is too cool, then an hour of free heat") {
    BrokenRules rules;
    rules.is_too_cool = true;
    CHECK(rules.until(false) == 180);
    CHECK(rules.limit.aside() == AsideCase::SafetyLimit);
    CHECK(rules.until(true) == 3599);
    CHECK(rules.until(false) == 179);
    // Both limits in the same pass: the longer time.
    BrokenRules both;
    CHECK(both.run(3420) == 3420);
    both.is_too_cool = true;
    CHECK(both.until(false) == 180);
    CHECK(both.limit.aside() == AsideCase::SafetyLimit);
}

TEST_CASE("F05 hard limit: the clock runs on through short gaps, not through long ones") {
    struct Case {
        int gap_s;
        int left_s;  // of the 60 min, after 30 min held back and the gap
    };
    for (const Case& now : {Case{1, 1799}, Case{119, 1681}, Case{120, 1800}, Case{600, 1800}, Case{1799, 1800},
                            Case{1800, 3600}, Case{7200, 3600}}) {
        CAPTURE(now.gap_s);
        BrokenRules rules;
        (void)rules.run(1800);
        rules.heat_wanted = false;
        CHECK(rules.run(now.gap_s) == 0);
        rules.heat_wanted = true;
        CHECK(rules.until(false) == now.left_s);
    }
}

TEST_CASE("F05 hard limit: the end that is foretold does not slip, also through a short gap") {
    BrokenRules rules;
    int end_s = 0;
    for (int second = 0; second < 3600; ++second) {
        rules.heat_wanted = second % 700 < 600;
        (void)rules.step();
        const int foretold_s = second + static_cast<int>((rules.limit.left_ms() + 999) / 1000);
        if (second == 0) {
            end_s = foretold_s;
        }
        CHECK(foretold_s == end_s);
    }
    CHECK(end_s == 3600);
    rules.heat_wanted = true;
    CHECK_FALSE(rules.step());
}

TEST_CASE("F05 hard limit: cold minutes are not forgotten without heat, only once heat has passed") {
    BrokenRules rules;
    rules.is_too_cool = true;
    CHECK(rules.run(100) == 100);
    rules.heat_wanted = false;
    (void)rules.run(7200);
    rules.heat_wanted = true;
    CHECK(rules.until(false) == 80);

    BrokenRules passed;
    passed.is_too_cool = true;
    CHECK(passed.run(100) == 100);
    passed.steps_aside = true;
    CHECK(passed.run(1) == 0);
    passed.steps_aside = false;
    CHECK(passed.until(false) == 180);
}

TEST_CASE("F05 hard limit: a gap before the first time of holding back does not count") {
    BrokenRules rules;
    rules.heat_wanted = false;
    (void)rules.run(100);
    rules.heat_wanted = true;
    CHECK(rules.until(false) == 3600);
}

TEST_CASE("F05 hard limit: one pass stepped aside does not end the time aside, which runs by the clock") {
    for (const bool is_too_cool : {false, true}) {
        for (const bool heat_wanted : {true, false}) {
            BrokenRules rules;
            rules.is_too_cool = is_too_cool;
            (void)rules.until(false);
            const AsideCase why = rules.limit.aside();
            const int aside_s = is_too_cool ? 3600 : 600;
            (void)rules.run(100);
            rules.steps_aside = true;
            rules.heat_wanted = heat_wanted;
            (void)rules.run(1);
            CHECK(rules.limit.aside() == why);
            (void)rules.run(50);
            rules.steps_aside = false;
            rules.heat_wanted = true;
            CHECK(rules.until(true) == aside_s - 152);
        }
    }
}

TEST_CASE("F05 hard limit: a pass stepped aside without heat wanted does not start the 60 minutes again") {
    BrokenRules rules;
    CHECK(rules.run(3000) == 3000);
    rules.steps_aside = true;
    rules.heat_wanted = false;
    CHECK(rules.run(1) == 0);
    rules.steps_aside = false;
    rules.heat_wanted = true;
    CHECK(rules.until(false) == 599);
}

TEST_CASE("F05 hard limit: with broken rules and random passes it always holds") {
    std::mt19937 random(5);
    const auto one_in = [&random](std::uint32_t count) { return random() % count == 0; };
    BrokenRules rules;
    std::uint64_t held_ms = 0;  // without heat that was wanted, gaps under 2 min included
    std::uint64_t cold_ms = 0;
    std::uint64_t gap_ms = 0;
    std::uint64_t free_ms = 0;  // since a limit was reached
    std::uint64_t needed_ms = 0;
    for (int pass = 0; pass < 3'000'000; ++pass) {
        rules.heat_wanted = one_in(400) ? !rules.heat_wanted : rules.heat_wanted || one_in(60);
        rules.is_too_cool = one_in(500) ? !rules.is_too_cool : rules.is_too_cool;
        rules.steps_aside = one_in(3000);
        const std::uint32_t step_ms = one_in(50) ? static_cast<std::uint32_t>(random() % 10'000) : 1000;
        const AsideCase before = rules.limit.aside();
        const bool held = rules.step(step_ms);
        REQUIRE((!held || (rules.heat_wanted && !rules.steps_aside)));
        free_ms += step_ms;
        if (held) {
            held_ms += step_ms + (held_ms > 0 && gap_ms < 120'000 ? gap_ms : 0);
            cold_ms += rules.is_too_cool ? step_ms : 0;
            gap_ms = 0;
            REQUIRE(free_ms >= needed_ms);
        } else if (rules.heat_wanted) {
            held_ms = cold_ms = gap_ms = 0;
        } else {
            gap_ms += step_ms;
            held_ms = gap_ms >= 1'800'000 ? 0 : held_ms;
        }
        REQUIRE(held_ms <= 3'600'000);
        REQUIRE(cold_ms <= 180'000);
        if (before == AsideCase::None && rules.limit.aside() != AsideCase::None) {
            free_ms = 0;
            needed_ms = rules.limit.aside() == AsideCase::TimeLimit ? 600'000 : 3'600'000;
        }
    }
}

/// One line of the table.
struct Line {
    AsideCase aside;
    std::function<void(ProtectionPass&)> apply;
};

std::vector<Line> table() {
    using Pass = ProtectionPass;
    return {
        {AsideCase::HeatingOff, [](Pass& pass) { pass.conditions.heating_enabled = false; }},
        {AsideCase::Hybrid, [](Pass& pass) { pass.algorithm = Algorithm::Hybrid; }},
        {AsideCase::Calibration, [](Pass& pass) { pass.conditions.calibrating = true; }},
        {AsideCase::ManualMode, [](Pass& pass) { pass.conditions.manual = true; }},
        {AsideCase::NoAnswer, [](Pass& pass) { pass.conditions.link_lost = true; }},
        {AsideCase::NoAnswer, [](Pass& pass) { pass.conditions.status_is_old = true; }},
        {AsideCase::BoilerFault, [](Pass& pass) { pass.conditions.boiler_fault = true; }},
        {AsideCase::HeatPump, [](Pass& pass) { pass.conditions.boiler_cools = true; }},
        {AsideCase::RoomUnknown, [](Pass& pass) { pass.room_c = kNan; }},
        {AsideCase::RoomUnknown, [](Pass& pass) { pass.room_c = 50.1F; }},
        {AsideCase::RoomUnknown, [](Pass& pass) { pass.room_c = -10.1F; }},
        {AsideCase::RoomUnknown, [](Pass& pass) { pass.target_c = kNan; }},
        {AsideCase::RoomUnknown, [](Pass& pass) { pass.target_c = kInfinity; }},
        {AsideCase::BuiltinSensor, [](Pass& pass) { pass.conditions.builtin_sensor_stands_in = true; }},
        {AsideCase::ColdRoom, [](Pass& pass) { pass.room_c = 9.9F; }},
        {AsideCase::EarlyStart, [](Pass& pass) { pass.conditions.early_start = true; }},
        {AsideCase::LimitsUnknown, [](Pass& pass) { pass.lowest_c = kNan; }},
        {AsideCase::LimitsUnknown, [](Pass& pass) { pass.highest_c = kInfinity; }},
        {AsideCase::LimitsUnknown, [](Pass& pass) { pass.lowest_c = pass.highest_c + 1.0F; }},
        {AsideCase::LimitsUnknown, [](Pass& pass) { pass.wanted_c = kInfinity; }},
        {AsideCase::LimitsUnknown, [](Pass& pass) { pass.wanted_c = kNan; }},
        {AsideCase::TimeJump, [](Pass& pass) { pass.now_ms += 9001; }},  // and the second of the pass
    };
}

TEST_CASE("F05 steps aside: each line of the table lets heat through at once and forgets the rest") {
    for (const Line& line : table()) {
        CAPTURE(text_of(line.aside));
        BurnerRig rig;
        rig.begin_rest();
        REQUIRE(rig.held);
        const ProtectionPass before = rig.pass;
        line.apply(rig.pass);
        CHECK_FALSE(rig.step());
        CHECK(rig.notes.aside == line.aside);
        const std::uint32_t now_ms = rig.pass.now_ms;
        rig.pass = before;
        rig.pass.now_ms = now_ms;
        CHECK(rig.run(3600) == 0);
        CHECK(rig.notes.aside == AsideCase::None);
        rig.begin_rest();  // and it goes on as before
        CHECK(rig.held);
    }
}

TEST_CASE("F05 steps aside: the words, which stay as they are once released") {
    CHECK(text_of(AsideCase::None).empty());
    CHECK(text_of(AsideCase::HeatingOff) == "heating off");
    CHECK(text_of(AsideCase::Hybrid) == "Hybrid");
    CHECK(text_of(AsideCase::Calibration) == "calibration");
    CHECK(text_of(AsideCase::ManualMode) == "manual mode");
    CHECK(text_of(AsideCase::NoAnswer) == "no answer from the boiler");
    CHECK(text_of(AsideCase::BoilerFault) == "boiler fault");
    CHECK(text_of(AsideCase::HeatPump) == "heat pump");
    CHECK(text_of(AsideCase::RoomUnknown) == "room temperature unknown");
    CHECK(text_of(AsideCase::BuiltinSensor) == "built-in sensor stands in");
    CHECK(text_of(AsideCase::ColdRoom) == "cold room");
    CHECK(text_of(AsideCase::EarlyStart) == "early start");
    CHECK(text_of(AsideCase::LimitsUnknown) == "limits unknown");
    CHECK(text_of(AsideCase::TimeJump) == "time jump");
    CHECK(text_of(AsideCase::TimeLimit) == "after the time limit");
    CHECK(text_of(AsideCase::SafetyLimit) == "after the safety limit");
    CHECK(text_of(AsideCase::RoomCoolsTooFast) == "room cools too fast");
}

TEST_CASE("F05 steps aside: of several reasons the first of the table counts") {
    const std::vector<Line> lines = table();
    for (std::size_t first = 0; first < lines.size(); ++first) {
        for (std::size_t second = first + 1; second < lines.size(); ++second) {
            BurnerRig rig;
            (void)rig.run(5);
            lines[second].apply(rig.pass);
            lines[first].apply(rig.pass);
            CHECK_FALSE(rig.step());
            CAPTURE(text_of(lines[first].aside));
            CAPTURE(text_of(lines[second].aside));
            CHECK(rig.notes.aside == std::min(lines[first].aside, lines[second].aside));
        }
    }
}

TEST_CASE("F05 steps aside: what is still allowed") {
    using Pass = ProtectionPass;
    const std::vector<std::function<void(Pass&)>> allowed = {
        [](Pass& pass) { pass.now_ms += 9000; },  // a pass after exactly 10 s
        [](Pass& pass) {
            pass.room_c = 10.0F;
            pass.target_c = 10.1F;
        },
        [](Pass& pass) { pass.lowest_c = pass.highest_c; },
        // The PID has no switching points.
        [](Pass& pass) { pass.switch_on_k = pass.switch_off_k = kNan; },
    };
    for (std::size_t index = 0; index < allowed.size(); ++index) {
        CAPTURE(index);
        BurnerRig rig;
        rig.begin_rest();
        allowed[index](rig.pass);
        CHECK(rig.step());
        CHECK(rig.notes.aside == AsideCase::None);
    }
    BurnerRig off;  // how PID and curve say "off"
    off.pass.wanted_c = kNan;
    off.pass.flow_c = kNoHeatC;
    (void)off.step();
    CHECK(off.notes.aside == AsideCase::None);
}

TEST_CASE("F05 steps aside: a switching point that is not a number, with curve and constant temperature") {
    for (const Algorithm algorithm : {Algorithm::Curve, Algorithm::ConstantFlow}) {
        for (const float bad_k : {kNan, kInfinity, -kInfinity}) {
            for (float ProtectionPass::* const point : {&ProtectionPass::switch_on_k, &ProtectionPass::switch_off_k}) {
                BurnerRig rig(algorithm);
                rig.begin_rest();
                rig.pass.*point = bad_k;
                CHECK_FALSE(rig.step());
                CHECK(rig.notes.aside == AsideCase::LimitsUnknown);
            }
        }
    }
}

TEST_CASE("F05 steps aside: the 10 minutes after a wait of an hour") {
    BurnerRig rig;
    rig.earn_margin();
    rig.ask_for(38.0F);
    CHECK(rig.run(3600) == 3600);
    CHECK_FALSE(rig.step());
    CHECK(rig.notes.aside == AsideCase::TimeLimit);
    rig.pass.conditions.boiler_fault = true;  // another reason meanwhile: its word, but the 10 minutes run on
    CHECK_FALSE(rig.step());
    CHECK(rig.notes.aside == AsideCase::BoilerFault);
    rig.pass.conditions.boiler_fault = false;
    (void)rig.run(598);
    CHECK(rig.notes.aside == AsideCase::TimeLimit);
    (void)rig.step();
    CHECK(rig.notes.aside == AsideCase::None);
    CHECK(rig.run(600) == 0);  // heat that flows stays, also below the margin
}

}  // namespace
