// F05, burner protection: the random attack (test plan, no. 3) and the times that are shown (tests of the display, no.
// 3 and 4). What must hold is from docs/features/F05-burner-protection.md; the boiler and its times are invented.
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

#include "burner_rig.h"
#include "burner_second_program.h"
#include "burner_true_boiler.h"

namespace {

using namespace ot3::control;
using namespace ot3::test;

constexpr std::int64_t kSecondMs = 1000;
constexpr std::int64_t kLongAgoMs = -10'000'000;

/// Keeps its own account of the pauses, and compares.
class PauseAccount {
public:
    void follow(const BurnerRig& rig, std::uint32_t step_ms, bool is_changed) {
        const BurnerReport report = rig.diary.report();
        const bool wants_heat = rig.pass.flow_c > kNoHeatC;
        changed_ = changed_ || is_changed;
        if (rig.held) {
            if (!is_open_) {
                *this = {};
                is_open_ = true;
                start_s_ = report.now_s;
            }
            // Heat is held back in this pass, so the time shown before has not passed.
            REQUIRE((!was_shown_ || changed_ || report.now_s <= until_s_));
            REQUIRE((!was_shown_ || changed_ || !rig.notes.resting || report.now_s <= rest_until_s_));
            held_ms_ += step_ms;
            gap_ms_ = 0;
        } else if (is_open_) {
            gap_ms_ += step_ms;
            if (wants_heat || gap_ms_ >= 120 * kSecondMs || report.aside != AsideCase::None || !rig.is_on) {
                check_end(report);
            }
        }
        const bool is_shown = report.phase == BurnerPhase::Resting || report.phase == BurnerPhase::Waiting;
        REQUIRE(is_shown == (is_open_ && held_ms_ > 30 * kSecondMs));
        if (is_shown) {
            REQUIRE(report.since_s == start_s_);
            REQUIRE((report.phase != BurnerPhase::Resting || report.pause.reason == PauseReason::LastBurn));
            REQUIRE(report.pause.until_s <= start_s_ + 3601);  // both are whole seconds: the start down, the end up
            check_time(rig, report);
            changed_ = changed_ && !rig.held;
            until_s_ = report.pause.until_s;
            rest_until_s_ = report.pause.rest_until_s;
            until_is_ = report.pause.until_is;
            was_shown_ = true;
        }
    }

private:
    /// The time shown may only move later for two reasons, also in a gap of the demand.
    void check_time(const BurnerRig& rig, const BurnerReport& report) const {
        const bool fell_below = until_is_ == PauseUntil::EndOfRest && report.pause.until_is == PauseUntil::TimeLimit &&
                                rig.notes.has_margin && !rig.notes.at_margin;
        REQUIRE((!was_shown_ || changed_ || report.pause.until_s <= until_s_ || fell_below));
    }
    void check_end(const BurnerReport& report) {
        is_open_ = false;
        const bool is_listed = report.pause_count > 0 && report.pauses[0].start_s == start_s_;
        REQUIRE(is_listed == (held_ms_ > 30 * kSecondMs));
        if (is_listed) {
            const std::int64_t minutes = std::max<std::int64_t>(((held_ms_ / kSecondMs) + 30) / 60, 1);
            REQUIRE(report.pauses[0].held_minutes == minutes);
        }
    }

    bool is_open_ = false;
    bool changed_ = false;
    bool was_shown_ = false;
    std::uint32_t start_s_ = 0;
    std::int64_t held_ms_ = 0;
    std::int64_t gap_ms_ = 0;
    std::uint32_t until_s_ = 0;
    std::uint32_t rest_until_s_ = 0;
    PauseUntil until_is_ = PauseUntil::EndOfRest;
};

/// What must always hold for one pass, with any input.
void check_pass(const BurnerRig& rig, float target_before_c) {
    const ProtectionPass& pass = rig.pass;
    if (!rig.held) {
        return;
    }
    REQUIRE(pass.flow_c > kNoHeatC);
    REQUIRE(rig.notes.aside == AsideCase::None);
    const bool uses_pid = pass.algorithm != Algorithm::Curve && pass.algorithm != Algorithm::ConstantFlow;
    const float moved_up_k =
        uses_pid ? 0.0F
                 : std::max({0.0F, pass.switch_on_k - defaults::kBandBottomK, pass.switch_off_k - defaults::kBandTopK});
    const float too_cool_k = pass.target_c - pass.room_c + moved_up_k;
    REQUIRE(too_cool_k < rig.level.limit_k);
    REQUIRE((!(pass.target_c - target_before_c > 0.05F) || too_cool_k <= 0.05F));
}

/// The settings that a user may change at any time.
void change_settings(Dice& dice, BurnerRig& rig) {
    switch (dice.below(4)) {
        case 0:
            rig.level = level_of(static_cast<std::uint8_t>(1 + dice.below(3)));
            break;
        case 1:
            rig.level.rest_ms = (10 + dice.below(36)) * 60'000;
            break;
        case 2:
            rig.pass.lowest_c = dice.one_in(3) ? 10.0F : dice.between(35.0F, 50.0F);
            rig.pass.highest_c = rig.pass.lowest_c + dice.between(5.0F, 25.0F);
            break;
        default:
            rig.pass.algorithm = static_cast<Algorithm>(dice.below(3));
            break;
    }
}

TEST_CASE("F05 random attack: impossible inputs") {
    constexpr std::array kFloats = {std::numeric_limits<float>::quiet_NaN(),
                                    std::numeric_limits<float>::infinity(),
                                    -std::numeric_limits<float>::infinity(),
                                    0.0F,
                                    -1.0F,
                                    1e30F};
    for (std::uint32_t seed = 1; seed <= 20; ++seed) {
        Dice dice(seed);
        BurnerRig rig(Algorithm::Pid, dice.below(0xFFFF'FFFF));
        const std::array<float*, 8> numbers = {&rig.pass.wanted_c,    &rig.pass.flow_c,      &rig.pass.lowest_c,
                                               &rig.pass.highest_c,   &rig.pass.target_c,    &rig.pass.room_c,
                                               &rig.pass.switch_on_k, &rig.pass.switch_off_k};
        int held = 0;
        for (int pass = 0; pass < 50'000; ++pass) {
            const float target_before_c = rig.pass.target_c;
            if (dice.one_in(200)) {
                const std::uint32_t now_ms = rig.pass.now_ms;
                rig.pass = {};
                rig.pass.now_ms = now_ms;
                rig.pass.algorithm = static_cast<Algorithm>(dice.below(5));
                rig.pass.lowest_c = 37.0F;
                rig.pass.highest_c = 60.0F;
                rig.pass.target_c = 21.0F;
                rig.pass.conditions.heating_enabled = true;
                rig.cool_by(dice.between(-0.4F, 0.4F));
            }
            rig.ask_for(dice.one_in(40) ? kNoHeatC : dice.between(37.0F, 41.0F));
            if (dice.one_in(100)) {
                float& number = *numbers.at(dice.below(numbers.size()));
                number = dice.one_in(2) ? kFloats.at(dice.below(kFloats.size()))
                                        : std::bit_cast<float>(dice.below(0xFFFF'FFFF));
            }
            if (dice.one_in(20)) {
                rig.pass.boiler = {.flame = dice.one_in(2), .ch_active = dice.one_in(2), .dhw_active = dice.one_in(9)};
            }
            (void)rig.step(dice.one_in(500) ? dice.below(0xFFFF'FFFF) : 1000);
            check_pass(rig, target_before_c);
            held += rig.held ? 1 : 0;
        }
        CHECK(held > 500);
    }
}

constexpr std::uint32_t kWindowsEvery = 6;

/// One house with a true boiler, and what is known about its burns. In every sixth the windows are opened so often that
/// it leaves heating alone for a day.
class House {
public:
    explicit House(std::uint32_t seed)
        : dice_(seed),
          rig_(static_cast<Algorithm>(seed % 3), dice_.below(0xFFFF'FFFF)),
          is_steady_(seed % 4 == 1),
          noise_k_(is_steady_ ? 0.002F : 0.01F),
          has_windows_(seed % kWindowsEvery == 0),
          boiler_(dice_, seed % 2 == 0),
          heard_(dice_, rig_.pass.now_ms) {
        rig_.level = level_of(static_cast<std::uint8_t>(1 + (seed / 3 % 3)));
        rig_.cool_by(0.0F);
    }

    void pass() {
        const std::uint32_t step_ms = pass_length_ms();
        const bool is_changed = dice_.one_in(4000);
        const float target_before_c = rig_.pass.target_c;
        if (is_changed) {
            change_settings(dice_, rig_);
        }
        now_ms_ += step_ms;
        boiler_.advance(step_ms, was_sent_);
        rig_.pass.boiler = heard_.hear(rig_.pass.now_ms + step_ms, boiler_.truth());
        live(is_changed);
        const bool was_resting = rig_.notes.resting;
        (void)rig_.step(step_ms);
        check_pass(rig_, target_before_c);
        REQUIRE(bare_.holds_back(rig_.pass, rig_.level, bare_notes_) == rig_.held);
        account_.follow(rig_, step_ms, is_changed);

        water_ms_ = rig_.pass.boiler.dhw_active ? now_ms_ : water_ms_;
        flame_ms_ = boiler_.heating_flame() && was_sent_ ? now_ms_ : flame_ms_;
        compare();
        if (rig_.notes.resting && !was_resting) {
            check_new_rest();
        }
        check_rest(was_resting);
        was_sent_ = rig_.pass.flow_c > kNoHeatC && !rig_.held;
    }

    int rests = 0;
    int short_rests = 0;       ///< after a burn of more than 5 min
    int passes_at_margin = 0;  ///< heat held back by the margin alone
    int days = 0;              ///< on which it left heating alone because the room cooled too fast
    int ended_days = 0;
    int rests_with_water = 0;
    std::array<int, 9> ends{};

private:
    /// The second program has to come to the same in every pass.
    void compare() {
        const AsideCase aside = rig_.notes.aside;
        const bool was_day = second_.is_day_aside();
        const bool held =
            second_.follow(now_ms_, rig_.pass, rig_.level, aside != AsideCase::None && aside < AsideCase::TimeLimit);
        REQUIRE(rig_.held == held);
        REQUIRE(rig_.notes.resting == second_.is_resting());
        REQUIRE((second_.is_day_aside() || aside != AsideCase::RoomCoolsTooFast));
        REQUIRE((!second_.is_day_aside() || aside == AsideCase::RoomCoolsTooFast || aside < AsideCase::TimeLimit));
        REQUIRE((aside != AsideCase::None || rig_.notes.starts_at_c == second_.starts_at_c(rig_.pass, rig_.level)));
        passes_at_margin += held && !second_.is_resting() ? 1 : 0;
        days += second_.is_day_aside() && !was_day ? 1 : 0;
        ended_days += was_day && !second_.is_day_aside() ? 1 : 0;
    }

    /// Mostly a second; short enough that the boiler, which lights again after 65 s, is seen off for 30 s before.
    std::uint32_t pass_length_ms() {
        if (dice_.one_in(2000)) {
            return 8000 + dice_.below(2001);
        }
        return dice_.one_in(30) ? 500 + dice_.below(2000) : 1000;
    }

    /// Room, target and demand of this pass.
    void live(bool is_changed) {
        room_c_ += dice_.between(-noise_k_, noise_k_) + ((rig_.pass.target_c - 0.05F - room_c_) * 0.003F);
        if (has_windows_ && dice_.one_in(1200)) {
            room_c_ -= 0.4F;  // somebody opens a window
        }
        if (dice_.one_in(3000)) {
            rig_.raise_by(dice_.one_in(2) ? 0.1F : -0.1F);
        }
        rig_.pass.room_c = room_c_;
        bool& fault = rig_.pass.conditions.boiler_fault;
        fault = dice_.one_in(fault ? 30 : 20'000) ? !fault : fault;
        is_idle_ = dice_.one_in(is_idle_ ? 200 : 1500) ? !is_idle_ : is_idle_;
        demand_k_ = std::clamp(demand_k_ + dice_.between(-0.05F, 0.05F), 0.1F, 5.0F);
        if (is_changed || dice_.one_in(1000)) {
            demand_k_ = dice_.between(0.1F, is_steady_ ? 1.0F : 5.0F);
        }
        if (is_idle_) {
            rig_.ask_for_nothing();
        } else {
            rig_.ask_for(rig_.pass.lowest_c + demand_k_);
        }
    }

    void check_new_rest() {
        ++rests;
        REQUIRE_FALSE(boiler_.heating_flame());  // no running flame is taken away
        REQUIRE(water_ms_ < flame_ms_);          // none after hot water that an answer showed
        rest_flame_ms_ = second_.flame_last();
        short_rests += second_.rest_ms(rig_.level) < std::int64_t{rig_.level.rest_ms} ? 1 : 0;
        had_water_ = false;
    }

    void check_rest(bool was_resting) {
        const std::int64_t rested_ms = now_ms_ - rest_flame_ms_;
        if (rig_.notes.resting) {
            REQUIRE(rested_ms < second_.rest_ms(rig_.level));
            rests_with_water += rig_.pass.boiler.dhw_active && !had_water_ ? 1 : 0;
            had_water_ = had_water_ || rig_.pass.boiler.dhw_active;
        } else if (was_resting && rig_.notes.release == ProtectionNotes::Release::RestOver) {
            REQUIRE(rested_ms >= second_.rest_ms(rig_.level));  // hot water does not move the end
        } else if (was_resting) {
            REQUIRE((rig_.notes.aside != AsideCase::None || rig_.notes.release != ProtectionNotes::Release::None));
        }
        const BurnerReport report = rig_.diary.report();
        if (report.pause_count > 0 && report.pauses[0].start_s != last_start_s_) {
            last_start_s_ = report.pauses[0].start_s;
            ++ends.at(static_cast<std::size_t>(report.pauses[0].end));
        }
    }

    Dice dice_;
    BurnerRig rig_;
    bool is_steady_;  // the room hardly moves and little heat is needed: long waits for the margin
    float noise_k_;
    bool has_windows_;
    TrueBoiler boiler_;
    HeardBits heard_;
    PauseAccount account_;
    SecondProgram second_;
    BurnerProtection bare_;  // the same without a display part; nobody reads its notes
    ProtectionNotes bare_notes_;
    float room_c_ = 21.0F;
    float demand_k_ = 3.0F;
    bool is_idle_ = false;
    bool was_sent_ = false;  // the last pass sent a request for heat
    bool had_water_ = false;
    std::int64_t now_ms_ = 0;
    std::int64_t flame_ms_ = kLongAgoMs;  // the last true flame for the heating
    std::int64_t water_ms_ = kLongAgoMs;  // the last hot water in an answer
    std::int64_t rest_flame_ms_ = kLongAgoMs;
    std::uint32_t last_start_s_ = 0;
};

TEST_CASE("F05 random attack: a boiler with known truth, taps, raised targets and changed settings") {
    constexpr std::uint32_t kHouses = 36;
    constexpr int kPasses = 50'000;
    constexpr int kPassesWithDay = 150'000;
    int rests = 0;
    int short_rests = 0;
    int passes_at_margin = 0;
    int days = 0;
    int ended_days = 0;
    int rests_with_water = 0;
    std::array<int, 9> ends{};
    for (std::uint32_t seed = 1; seed <= kHouses; ++seed) {
        CAPTURE(seed);
        House house(seed);
        const int passes = seed % kWindowsEvery == 0 ? kPassesWithDay : kPasses;
        for (int pass = 0; pass < passes; ++pass) {
            CAPTURE(pass);
            house.pass();
        }
        rests += house.rests;
        short_rests += house.short_rests;
        passes_at_margin += house.passes_at_margin;
        days += house.days;
        ended_days += house.ended_days;
        rests_with_water += house.rests_with_water;
        for (std::size_t end = 0; end < ends.size(); ++end) {
            ends.at(end) += house.ends.at(end);
        }
    }
    CHECK(rests >= 200);
    CHECK(short_rests >= 30);
    CHECK(passes_at_margin >= 5000);
    CHECK(days >= 6);
    CHECK(ended_days >= 3);
    CHECK(rests_with_water >= 20);
    for (const PauseEnd end :
         {PauseEnd::RestOver, PauseEnd::EnoughDemand, PauseEnd::RoomTooCool, PauseEnd::TargetRaised, PauseEnd::NoDemand,
          PauseEnd::TimeLimit, PauseEnd::SteppedAside}) {
        CAPTURE(text_of(end));
        CHECK(ends.at(static_cast<std::size_t>(end)) >= 3);
    }
    CHECK(ends.at(static_cast<std::size_t>(PauseEnd::SafetyLimit)) == 0);
}

}  // namespace
