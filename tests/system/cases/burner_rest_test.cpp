// Burner protection (F05) in the simulated house: what the rules allow it, and that they allow nothing else.
#include "burner_rest.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>

#include "controllers.h"
#include "planted_fault.h"
#include "simulation.h"
#include "tampered.h"

namespace ot3::sim {
namespace {

constexpr std::uint8_t kBalanced = 2;

/// Room at the target after the first hour, and the boiler is too strong for it.
Scenario short_burns(std::uint8_t level) {
    return cold_house(4, Algorithm::Pid)
        .at(0, Knob::RoomStartC, 20)
        .at(0, Knob::OutsideMeanC, -5)
        .at(0, Knob::BurnerProtection, level);
}

void claims_to_rest(const Moment& now, ThermostatState& state) {
    constexpr std::int64_t kFromMs = 5 * kHourMs / 2;
    if (now.total_ms >= kFromMs) {
        rest(state);
        state.held_back = true;
    }
}

TEST_CASE("burner protection rests in the simulated house and breaks no rule") {
    Simulation house{short_burns(kBalanced), *controller_by_name("core")};
    std::int64_t held_ms = 0;
    while (!house.finished()) {
        house.tick();
        held_ms += house.state().held_back ? house.truth().tick_ms : 0;
    }
    CHECK_MESSAGE(house.rules().violations().empty(), text_of(house.rules().violations()));
    CHECK(held_ms > 20 * kMinuteMs);
}

TEST_CASE("no rest is excused while burner protection is off, nor one that does not end") {
    const Tampering endless{.name = "endless rest", .state = claims_to_rest, .word = {}};
    for (const std::uint8_t level : {std::uint8_t{0}, kBalanced}) {
        CAPTURE(level);
        const RunResult result = run(short_burns(level), tampered(*controller_by_name("core"), endless));
        CHECK(std::ranges::count(result.violations, Rule::MemoryFollows, &Violation::rule) > 0);
    }
}

/// A pause with the PID: the flame went out `after_flame_ms` ago, and since then heat is held back.
struct Pause {
    Truth truth;
    ThermostatState state;
    std::int64_t after_flame_ms = 10 * kMinuteMs;
};

bool is_allowed(const std::function<void(Pause&)>& change) {
    constexpr float kTargetC = 20.0F;
    Pause pause;
    pause.truth.tick_ms = kSecondMs;
    pause.truth.highest_flow_c = 70.0;
    pause.truth.settings.room_setpoint_c = kTargetC;
    pause.truth.settings.kp = 20.0F;
    pause.truth.settings.pid_floor_c = 35.0F;
    pause.truth.settings.band_top_k = 0.15F;
    pause.truth.settings.band_bottom_k = -0.15F;
    pause.truth.settings.burner_protection = kBalanced;
    pause.state.room_c = kTargetC - 0.05F;
    pause.state.integral_c = 45.0F;  // far above the margin
    pause.state.held_back = true;
    change(pause);
    BurnerRest rest;
    ThermostatState heats = pause.state;
    heats.heating = true;
    heats.held_back = false;
    pause.truth.flame = true;
    CHECK_FALSE(rest.update(pause.truth, heats));
    pause.truth.flame = false;
    bool is_allowed = false;
    while (pause.truth.now_ms < pause.after_flame_ms) {
        pause.truth.now_ms += pause.truth.tick_ms;
        is_allowed = rest.update(pause.truth, pause.state);
    }
    return is_allowed;
}

TEST_CASE("a rest is allowed only within the limits of burner protection") {
    CHECK(is_allowed([](Pause&) {}));
    CHECK(is_allowed([](Pause& pause) { pause.after_flame_ms = 25 * kMinuteMs; }));
    CHECK_FALSE(is_allowed([](Pause& pause) { pause.after_flame_ms = 26 * kMinuteMs; }));
    CHECK_FALSE(is_allowed([](Pause& pause) { pause.truth.settings.burner_protection = 0; }));
    CHECK_FALSE(is_allowed([](Pause& pause) { pause.truth.settings.mode = HeatingMode::Manual; }));
    CHECK_FALSE(is_allowed([](Pause& pause) { pause.truth.settings.algorithm = Algorithm::Hybrid; }));
    CHECK_FALSE(is_allowed([](Pause& pause) { pause.state.room_failed = true; }));
    CHECK_FALSE(is_allowed([](Pause& pause) { pause.state.link_lost = true; }));
    CHECK_FALSE(is_allowed([](Pause& pause) { pause.state.held_back = false; }));
    CHECK_FALSE(is_allowed([](Pause& pause) { pause.state.heating = true; }));
    CHECK_FALSE(is_allowed([](Pause& pause) { pause.state.flow_setpoint_c = 40.0F; }));
}

TEST_CASE("a rest ends at the comfort limit, which follows switching points that were moved up") {
    const auto is_cooler = [](Pause& pause) { pause.state.room_c -= 0.12F; };
    CHECK_FALSE(is_allowed(is_cooler));
    const auto with_curve = [](float switch_off_k) {
        return [switch_off_k](Pause& pause) {
            pause.truth.settings.algorithm = Algorithm::Curve;
            pause.truth.settings.band_top_k = switch_off_k;
        };
    };
    CHECK(is_allowed(with_curve(0.15F)));
    CHECK_FALSE(is_allowed(with_curve(0.3F)));
}

TEST_CASE("the wait for the margin is longer than a rest, but not longer than an hour") {
    const auto asks_for_little = [](std::int64_t after_flame_ms) {
        return [after_flame_ms](Pause& pause) {
            pause.state.integral_c = 35.0F;  // with the room 1 K above the floor
            pause.after_flame_ms = after_flame_ms;
        };
    };
    CHECK(is_allowed(asks_for_little(59 * kMinuteMs)));
    CHECK_FALSE(is_allowed(asks_for_little(61 * kMinuteMs)));
}

}  // namespace
}  // namespace ot3::sim
