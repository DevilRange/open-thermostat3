#pragma once

#include <cstdint>

#include "ot3/burner_diary.h"
#include "ot3/burner_protection.h"
#include "ot3/control_settings.h"

namespace ot3::test {

inline constexpr int kMinuteS = 60;
inline constexpr float kNoHeatC = 10.0F;
inline constexpr int kShortBurnS = 4 * kMinuteS;  ///< short enough for the whole rest and the whole margin

inline control::ProtectionLevel level_of(std::uint8_t number) {
    return control::protection_level({.level = number}).value();
}

/// Burner protection and its display part alone, with a pass every second. Without other orders: Balanced, the PID far
/// above its margin, the room just warm enough, a boiler that answers and has no flame.
struct BurnerRig {
    explicit BurnerRig(control::Algorithm algorithm = control::Algorithm::Pid, std::uint32_t start_ms = 1000) {
        pass.now_ms = start_ms;
        pass.algorithm = algorithm;
        pass.lowest_c = 37.0F;
        pass.highest_c = 60.0F;
        pass.target_c = 21.0F;
        pass.conditions.heating_enabled = true;
        ask_for(50.0F);
        cool_by(0.0F);
    }

    /// What the algorithm asks for, within the limits.
    void ask_for(float wanted_c) {
        pass.wanted_c = wanted_c;
        pass.flow_c = wanted_c;
    }
    /// The PID at its lowest value, or the band above its upper point.
    void ask_for_nothing() { pass.flow_c = pass.wanted_c = kNoHeatC; }
    void cool_by(float too_cool_k) { pass.room_c = pass.target_c - too_cool_k; }
    void raise_by(float step_k) { pass.target_c += step_k; }

    bool step(std::uint32_t step_ms = 1000) {
        pass.now_ms += step_ms;
        if (is_on) {
            held = protection.holds_back(pass, level, notes);
        } else {
            protection = {};
            notes = {};
            held = false;
        }
        diary.follow(pass, {.is_on = is_on, .is_held_back = held, .notes = notes});
        return held;
    }
    /// Returns the seconds held back.
    int run(int seconds) {
        int held_s = 0;
        for (int second = 0; second < seconds; ++second) {
            held_s += step() ? 1 : 0;
        }
        return held_s;
    }
    void flame(bool burns) { pass.boiler = {.flame = burns, .ch_active = true, .dhw_active = false}; }
    void tap(bool is_open) { pass.boiler.dhw_active = is_open; }
    /// A burn of so many seconds: that is the time between the first and the last pass with a flame. Then it is off.
    int burn(int seconds) {
        flame(true);
        const int held_s = run(seconds + 1);
        flame(false);
        return held_s;
    }
    /// A burn of so many seconds that the control ends. No heat is wanted afterwards.
    void burn_by_control(int seconds) {
        flame(true);
        (void)run(seconds);
        ask_for_nothing();
        (void)step();
        flame(false);
    }
    /// So that a whole rest is running, 30 s after the last flame of a short burn that the boiler has ended.
    void begin_rest() {
        (void)burn(kShortBurnS);
        (void)run(30);
    }
    /// The same after a burn that the control has ended, so that its margin applies too.
    void begin_rest_with_margin() {
        burn_by_control(kShortBurnS);
        ask_for(50.0F);
        (void)run(30);
    }
    /// So that the whole margin applies and nothing else is left: no rest, no watch. No heat is wanted.
    void earn_margin() {
        burn_by_control(kShortBurnS);
        (void)run(80 * kMinuteS);
    }

    control::BurnerProtection protection;
    control::BurnerDiary diary;
    control::ProtectionLevel level = level_of(2);
    control::ProtectionPass pass;
    control::ProtectionNotes notes;
    bool is_on = true;
    bool held = false;
};

}  // namespace ot3::test
