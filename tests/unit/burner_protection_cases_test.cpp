// Five cases in which burner protection (F05) once made something worse than without it, found by the critic on
// 2026-12-30 in the text of F05 at commit 2ab8048. The rules were changed for them; "before" and "after the change"
// mean that. The expected values are the critic's. All numbers are invented or come from simulated houses; nothing was
// measured on a device. "House models" in the comments: 10 or 6 random houses, or tests/system with the rules patched
// into core/; Balanced.
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>

#include "burner_rig.h"
#include "ot3/ot_answers.h"

namespace {

using namespace ot3;
using namespace ot3::test;

using ot3::control::Algorithm;

constexpr int kMinute = 60;
constexpr int kBurnS = 5 * kMinute;  // the final rule gives the whole rest up to here; the critic's burns had 20 min

/// The module as the critic's cases call it: Balanced, once a second.
class Rules {
public:
    explicit Rules(Algorithm algorithm = Algorithm::Curve) : rig_(algorithm, 0) {}

    void set_points(double switch_on_k, double switch_off_k) {
        rig_.pass.switch_on_k = static_cast<float>(switch_on_k);
        rig_.pass.switch_off_k = static_cast<float>(switch_off_k);
    }
    bool hold(bool heat_wanted, float target_c, float too_cool_k, const link::BurnBits& boiler) {
        rig_.pass.target_c = target_c;
        rig_.cool_by(too_cool_k);
        rig_.pass.boiler = boiler;
        if (heat_wanted) {
            rig_.ask_for(50.0F);
        } else {
            rig_.ask_for_nothing();
        }
        return rig_.step();
    }

private:
    BurnerRig rig_;
};

// ---- A course of the boiler's bits, sent through the real core ----

constexpr std::uint8_t kHeating = 0x02;
constexpr std::uint8_t kHotWater = 0x04;
constexpr std::uint8_t kFlame = 0x08;

constexpr int kNever = 60 * kMinute;

/// Heat is wanted for the whole hour and the room is just warm enough. The boiler lights again only at the end of the
/// hour, so every second held back is the work of the rules. At `raised_at_s` the user raises the target by one step of
/// 0.1 K. Returns the whole minutes held back; Off has 0.
template <typename StatusAt>
int minutes_held_back(StatusAt status_at, int raised_at_s = kNever) {
    constexpr int kAnswerEveryS = 3;  // core/ asks for ID 0 about every 2.5 s
    link::BoilerModel boiler;
    Rules rules;
    int held_s = 0;
    for (int second = 0; second < 60 * kMinute; ++second) {
        if (second % kAnswerEveryS == 0) {
            const link::Frame answer{.type = link::MessageType::ReadAck, .data_id = 0, .data = status_at(second)};
            link::evaluate_answer(answer, Deviations{}, boiler);
        }
        const bool raised = second >= raised_at_s;
        const bool held = rules.hold(true, raised ? 21.1F : 21.0F, raised ? 0.06F : -0.04F, link::burn_bits(boiler));
        held_s += held ? 1 : 0;
    }
    return held_s / kMinute;
}

/// Burns for 5 minutes, then a tap is open for `tap_s`. The flame stays on for `outlives_s` after the hot water bit.
/// If the boiler `lights_again`, it does so a minute later and for 2 minutes only: its water is still hot from the tap.
struct TapDuringBurn {
    int tap_s = 0;
    int outlives_s = 0;
    int starts_later_s = 0;
    bool lights_again = true;

    std::uint8_t operator()(int second) const {
        const int since_tap = second - kBurnS - starts_later_s;
        const int since_flame = since_tap - tap_s - outlives_s;
        const bool second_burn = lights_again && since_flame >= kMinute && since_flame < 3 * kMinute;
        if (since_tap >= 0 && since_tap < tap_s) {
            return kHeating | kHotWater | (tap_s >= kMinute ? kFlame : 0);  // too short a tap lights no flame
        }
        return since_tap < 0 || since_flame < 0 || second_burn ? kHeating | kFlame : kHeating;
    }
};

// ---- A small house for the case with the switching points ----

struct HouseResult {
    double mean_above_target_k = 0.0;
    double lowest_above_target_k = 100.0;
    int starts = 0;
};

/// Ten days with constant outside and water temperature. The water is just warm enough to hold the room between the
/// switching points. `rules` = nullptr: Off.
HouseResult ten_days(double switch_on_k, double switch_off_k, double water_c, Rules* rules) {
    constexpr int kDay = 86'400;
    constexpr double kTargetC = 21.0;
    constexpr double kLossWPerK = 130.0;
    constexpr double kRadiatorWPerK = 140.0;
    constexpr double kRoomJPerK = 8.0e6;
    constexpr double kWaterJPerK = 4.2e5;
    constexpr double kOutsideC = 5.0;
    constexpr double kLowestFlameW = 5000.0;
    constexpr int kBoilerWaitS = 180;
    double room_c = kTargetC + switch_on_k;
    double flow_c = water_c;
    bool wanted = false;
    bool flame = false;
    int off_since = -kBoilerWaitS;
    HouseResult result;
    for (int second = 0; second < 10 * kDay; ++second) {
        const double above_k = room_c - kTargetC;
        wanted = wanted ? above_k <= switch_off_k : above_k < switch_on_k;
        const bool held = rules != nullptr && rules->hold(wanted, 21.0F, static_cast<float>(-above_k),
                                                          {.flame = flame, .ch_active = wanted, .dhw_active = false});
        const bool requested = wanted && !held;
        const bool was_burning = flame;
        flame = requested && (flame ? flow_c < water_c + 5.0 : flow_c < water_c && second - off_since >= kBoilerWaitS);
        off_since = was_burning && !flame ? second : off_since;
        result.starts += flame && !was_burning ? 1 : 0;
        const double given_w = std::max(0.0, kRadiatorWPerK * (flow_c - room_c));
        flow_c += ((flame ? kLowestFlameW : 0.0) - given_w) / kWaterJPerK;
        room_c += (given_w - kLossWPerK * (room_c - kOutsideC)) / kRoomJPerK;
        if (second >= kDay) {
            result.mean_above_target_k += (room_c - kTargetC) / (9.0 * kDay);
            result.lowest_above_target_k = std::min(result.lowest_above_target_k, room_c - kTargetC);
        }
    }
    return result;
}

HouseResult ten_days_protected(double switch_on_k, double switch_off_k, double water_c,
                               Algorithm algorithm = Algorithm::Curve) {
    Rules rules(algorithm);
    rules.set_points(switch_on_k, switch_off_k);
    return ten_days(switch_on_k, switch_off_k, water_c, &rules);
}

}  // namespace

// Case 1. Curve or constant temperature, a user who has moved the switching points up (HysteresisBot and HysteresisTop
// 0.5 and 0.8 instead of -0.15 and 0.15), and water that just suffices. The comfort limit counts from the target, so
// heat may come back only 0.8 K below the point at which the control itself switches on.
//   Mean room above the target   Off     Balanced   after the change
//   this house                   +0.58   -0.05      +0.39 K
//   tests/system, curve          +0.50   -0.12      +0.33 K
// Must come out: never more than 0.3 K below Off, as the pass table of F05 demands. Default points: no difference.
TEST_CASE("F05 case 1: switching points above the target") {
    constexpr double kWaterC = 34.5;
    constexpr double kAllowedK = 0.3;
    const HouseResult off = ten_days(0.5, 0.8, kWaterC, nullptr);
    const HouseResult protected_house = ten_days_protected(0.5, 0.8, kWaterC);
    CHECK(protected_house.mean_above_target_k > off.mean_above_target_k - kAllowedK);
    CHECK(protected_house.lowest_above_target_k > off.lowest_above_target_k - kAllowedK);

    // The PID, always far above its margin, rests by the same rules but has no switching points.
    CHECK(ten_days_protected(-0.15, 0.15, kWaterC).mean_above_target_k ==
          ten_days_protected(-0.15, 0.15, kWaterC, Algorithm::Pid).mean_above_target_k);
}

// Case 2. A tap is open for a minute during a burn, and the flame stays on some seconds longer than the hot water bit.
// These seconds count as the first burn after hot water and use up its exemption, so the short burn that follows, with
// water still hot from the tap, starts a full rest. The room got almost no heat from either.
//   Heat held back in the hour: Off 0, Balanced 25 min, after the change 0.
//   House models, heat back after a tap that interrupted heating: Off 31, Balanced 43 min (10 taps a day),
//   Off 34, Balanced 45 (40 a day); after the change 34 in both. F05 allows 3 min more than Off.
// Must come out: the same as with a flame that goes off together with the bit.
TEST_CASE("F05 case 2: the flame outlives the hot water bit") {
    constexpr int kTapS = 60;
    for (const int outlives_s : {0, 9, 20}) {
        CAPTURE(outlives_s);
        const TapDuringBurn course{.tap_s = kTapS, .outlives_s = outlives_s};
        CHECK(minutes_held_back(course) == 0);
    }
}

// Case 3. A tap is open for 3 s during a burn and puts the flame out. core/ believes a status bit only after two equal
// answers, so the hot water bit stands in one answer and never counts: the burn looks as if the boiler had ended it.
//   Heat held back in the hour: Off 0, Balanced 25 min, after the change 0.
//   House models, 10 taps of 3 to 6 s a day, heat back: Off 24, Balanced 35 min; after the change 25, but only together
//   with "a burn is over after 30 s without flame" (this change alone, other houses: Off 23, Balanced 34, after 31).
//   tests/system, 25 taps of 4 s a day: lowest room -0.11 K Off, -0.29 K Balanced.
// Must come out: no rest if any answer had the bit, from 30 s before the flame went off until the burn is over. A tap
// between two answers stays unseen; nothing can be done about that.
TEST_CASE("F05 case 3: a short tap during a burn") {
    for (const int starts_later_s : {0, 1, 2}) {  // against the answers, which come every 3 s
        CAPTURE(starts_later_s);
        const TapDuringBurn course{.tap_s = 3, .starts_later_s = starts_later_s, .lights_again = false};
        CHECK(minutes_held_back(course) == 0);
    }
}

// Case 4. The boiler ends a burn, and within the next 30 s, or just before, the user raises the target by one step. The
// raise ends a rest, but there is none yet: it begins when the 30 s are over, against the promise "heats at once".
//   Heat held back in the hour: Off 0, Balanced 24 min, after the change 0.
//   The critic's copy of the rules, raise by 0.2 K 5 s before to 10 s after the flame went off: 1470 s, after the
//   change 0.
// Must come out (test plan of F05, 2): nothing held back when raised 5 s before, 0, 3, 10 or 31 s after the flame goes
// off. Raised 20 s before, the burn goes on long enough to count as a new one, and a rest follows.
TEST_CASE("F05 case 4: the target raised just after the flame went off") {
    const TapDuringBurn no_tap{.tap_s = 0, .lights_again = false};
    for (const int raised_s : {-5, 0, 3, 10}) {  // counted from the moment the flame goes off
        CAPTURE(raised_s);
        CHECK(minutes_held_back(no_tap, kBurnS + raised_s) == 0);
    }
    CHECK(minutes_held_back(no_tap, kBurnS + 31) == 0);
    CHECK(minutes_held_back(no_tap, kBurnS - 20) == 24);
}

// Case 5. As case 1, but the user has moved only the upper switching point up (HysteresisTop). Off then keeps the room
// above the target for good, because the water never brings it to the upper point. With the limit counted from the
// lower point alone, F05 lets it fall below the target.
//   Mean room against Off            -0.15/+0.8, 34.5 C   -0.15/+1.5, 36 C
//   without the change               -0.62                -0.70 K
//   after the change                 -0.19                -0.27 K
//   other house model, +0.8, 38 C    -0.72, after the change -0.18 K
// Must come out: at most 0.3 K colder than Off (pass table of F05) and not more starts. Default points: no difference.
TEST_CASE("F05 case 5: only the upper switching point moved up") {
    constexpr double kSwitchOnK = -0.15;
    constexpr double kAllowedK = 0.3;
    struct Setting {
        double switch_off_k;
        double water_c;
    };
    for (const Setting& setting : {Setting{0.8, 34.5}, Setting{1.5, 36.0}}) {
        CAPTURE(setting.switch_off_k);
        const HouseResult off = ten_days(kSwitchOnK, setting.switch_off_k, setting.water_c, nullptr);
        const HouseResult protected_house = ten_days_protected(kSwitchOnK, setting.switch_off_k, setting.water_c);
        CHECK(protected_house.mean_above_target_k > off.mean_above_target_k - kAllowedK);
        CHECK(protected_house.starts <= off.starts);
    }
}

// The changes must not switch the protection off: a burn that the boiler ends by itself still gets its rest.
// It counts from the last flame. With the 30 s before a burn is over, 24 whole minutes of holding back are left of 25.
TEST_CASE("F05: a burn without hot water is followed by a rest") {
    const TapDuringBurn no_tap{.tap_s = 0, .lights_again = false};
    CHECK(minutes_held_back(no_tap) == 24);
}
