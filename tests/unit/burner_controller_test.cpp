// F05, burner protection in the control pass: what it is told there, and what it changes. Every expected value is from
// docs/features/F05-burner-protection.md.
#include <doctest/doctest.h>

#include <cstdint>
#include <functional>
#include <limits>
#include <utility>
#include <vector>

#include "control_rig.h"

namespace {

using namespace ot3::control;
using ot3::kIdleFlowC;
using ot3::test::ControlRig;

/// Constant water temperature, Balanced, the chosen sensor is a thermometer. The room was too cool and is just warm
/// enough by now: it still heats.
struct ProtectedRig : ControlRig {
    explicit ProtectedRig(Algorithm algorithm = Algorithm::ConstantFlow,
                          BurnerProtectionSettings protection = {.level = 2}) {
        settings.heating.mode = HeatingMode::Heat;
        settings.heating.algorithm = algorithm;
        settings.heating.room_setpoint_c = 21.0F;
        settings.heating.burner_protection = protection;
        settings.sensors.room_source = RoomSource::Ble;
        settings.sensors.fallback_to_builtin = true;
        builtin.temperature_c = 21.0;
        hybrid.flow_c = 45.0F;
        readings.ble = {.ready = true, .good = true, .value_c = 20.8F};
        passes(60);
        readings.ble.value_c = 21.0F;
        passes(600);
    }
    void burn_and_rest() {
        link_state.burn = {.flame = true, .ch_active = true, .dhw_active = false};
        passes(240);
        link_state.burn = {};
        passes(59);  // of these 30 s with heat held back
    }
    void change(void (*what)(ControlSettings&)) {
        what(settings);
        change_settings();
    }
    [[nodiscard]] ProtectionState state() const { return controller.burner_protection(); }
    [[nodiscard]] bool heats() const { return controller.flow_setpoint() > kIdleFlowC && requests().heating; }
};

TEST_CASE("F05 in the control pass: a rest takes the request for heat away, and only that") {
    ProtectedRig rig;
    CHECK(rig.heats());
    const float flow_c = rig.controller.flow_setpoint();
    const ot3::Requests before = rig.requests();
    rig.burn_and_rest();
    CHECK(rig.state().is_held_back);
    CHECK(rig.controller.flow_setpoint() == kIdleFlowC);
    const ot3::Requests during = rig.requests();
    CHECK_FALSE(during.heating);
    CHECK(during.hot_water == before.hot_water);
    CHECK(during.cooling == before.cooling);
    CHECK(rig.controller.burner_report().phase == BurnerPhase::Ready);
    rig.pass();
    CHECK(rig.controller.burner_report().phase == BurnerPhase::Resting);
    rig.passes(25 * 60);
    CHECK_FALSE(rig.state().is_held_back);
    CHECK(rig.controller.flow_setpoint() == flow_c);
    CHECK(rig.heats());
}

TEST_CASE("F05 in the control pass: every reason to step aside gets there") {
    using Change = std::function<void(ProtectedRig&)>;
    const std::vector<std::pair<AsideCase, Change>> cases = {
        {AsideCase::HeatingOff,
         [](ProtectedRig& rig) { rig.change([](ControlSettings& all) { all.heating.mode = HeatingMode::Off; }); }},
        {AsideCase::Hybrid,
         [](ProtectedRig& rig) {
             rig.change([](ControlSettings& all) { all.heating.algorithm = Algorithm::Hybrid; });
         }},
        {AsideCase::Calibration, [](ProtectedRig& rig) { rig.hybrid.calibration = true; }},
        {AsideCase::ManualMode,
         [](ProtectedRig& rig) { rig.change([](ControlSettings& all) { all.heating.mode = HeatingMode::Manual; }); }},
        {AsideCase::NoAnswer, [](ProtectedRig& rig) { rig.link_state.lost = true; }},
        {AsideCase::NoAnswer, [](ProtectedRig& rig) { rig.link_state.status_is_old = true; }},
        {AsideCase::BoilerFault, [](ProtectedRig& rig) { rig.link_state.boiler_fault = true; }},
        {AsideCase::HeatPump, [](ProtectedRig& rig) { rig.link_state.cooling_supported = true; }},
        {AsideCase::BuiltinSensor, [](ProtectedRig& rig) { rig.readings.ble.good = false; }},
        {AsideCase::EarlyStart, [](ProtectedRig& rig) { rig.readings.early_start = true; }},
        {AsideCase::LimitsUnknown,
         [](ProtectedRig& rig) {
             rig.change([](ControlSettings& all) { all.heating.band.top_k = std::numeric_limits<float>::infinity(); });
         }},
        {AsideCase::TimeJump, [](ProtectedRig& rig) { rig.now_ms += 10'000; }},
    };
    for (const auto& [aside, apply] : cases) {
        CAPTURE(text_of(aside));
        ProtectedRig rig;
        rig.burn_and_rest();
        REQUIRE(rig.state().is_held_back);
        apply(rig);
        rig.pass();
        CHECK_FALSE(rig.state().is_held_back);
        CHECK(rig.state().notes.aside == aside);
        CHECK(rig.controller.burner_report().aside == aside);
    }
}

TEST_CASE("F05 in the control pass: switched off for one pass, nothing goes on afterwards") {
    ProtectedRig rig;
    rig.burn_and_rest();
    rig.passes(10);  // longer than 30 s, so that it is listed
    REQUIRE(rig.state().is_held_back);
    rig.change([](ControlSettings& all) { all.heating.burner_protection.level = 0; });
    rig.pass();
    CHECK_FALSE(rig.state().is_on);
    CHECK(rig.heats());
    CHECK(rig.controller.burner_report().pauses[0].end == PauseEnd::SwitchedOff);
    rig.change([](ControlSettings& all) { all.heating.burner_protection.level = 2; });
    rig.passes(600);
    CHECK(rig.state().is_on);
    CHECK_FALSE(rig.state().is_held_back);
}

TEST_CASE("F05 in the control pass: Hybrid is not touched") {
    ProtectedRig rig(Algorithm::Hybrid);
    rig.burn_and_rest();
    CHECK_FALSE(rig.state().is_held_back);
    CHECK(rig.controller.flow_setpoint() == 45.0F);
}

TEST_CASE("F05 in the control pass: the margin counts from the PID floor, not from CH min") {
    ProtectedRig rig(Algorithm::Pid);
    rig.change([](ControlSettings& all) {
        all.heating.ch_min_c = 40.0F;
        all.heating.pid_floor_c = 37.0F;
    });
    rig.pass();
    CHECK(rig.state().notes.starts_at_c == 37.0F);  // no burn has ended yet: no margin
    rig.readings.ble.value_c = 20.5F;
    rig.passes(600);
    REQUIRE(rig.heats());
    rig.link_state.burn = {.flame = true, .ch_active = true, .dhw_active = false};
    rig.passes(200);
    rig.readings.ble.value_c = 24.0F;  // the control ends the burn
    rig.passes(60);
    REQUIRE_FALSE(rig.heats());
    rig.link_state.burn = {};
    rig.passes(60);
    CHECK(rig.state().notes.starts_at_c == 39.0F);
    rig.change([](ControlSettings& all) { all.heating.pid_floor_c = 0.0F; });
    rig.pass();
    CHECK(rig.state().notes.starts_at_c == 12.0F);
}

TEST_CASE("F05 in the control pass: a room that cools too fast, and only switching off ends the day aside early") {
    ProtectedRig rig;
    for (int number = 0; number < 2; ++number) {
        CHECK(rig.state().notes.aside == AsideCase::None);
        rig.burn_and_rest();
        REQUIRE(rig.state().is_held_back);
        rig.readings.ble.value_c = 20.6F;  // too cool: the rest ends, and the room goes on falling
        rig.passes(600);
        CHECK(rig.heats());
        rig.readings.ble.value_c = 21.0F;
        rig.passes(600);
    }
    CHECK(rig.state().notes.aside == AsideCase::RoomCoolsTooFast);
    const BurnerReport report = rig.controller.burner_report();
    CHECK(report.aside == AsideCase::RoomCoolsTooFast);
    CHECK(report.aside_until_s == report.since_s + 86'400);
    rig.change([](ControlSettings& all) { all.heating.burner_protection.level = 3; });
    rig.burn_and_rest();
    CHECK(rig.heats());
    CHECK(rig.controller.burner_report().aside_until_s == report.aside_until_s);
    rig.change([](ControlSettings& all) { all.heating.burner_protection.level = 0; });
    rig.pass();
    rig.change([](ControlSettings& all) { all.heating.burner_protection.level = 2; });
    rig.burn_and_rest();
    CHECK(rig.state().is_held_back);
}

TEST_CASE("F05 off: a burn is counted all the same; left out in a reduced start: nothing of it runs (decision 68)") {
    bool is_left_out = false;
    SUBCASE("off") {}
    SUBCASE("left out, whatever the level says") {
        is_left_out = true;
    }
    ProtectedRig rig(Algorithm::ConstantFlow,
                     {.level = is_left_out ? std::uint8_t{2} : std::uint8_t{0}, .left_out = is_left_out});
    rig.burn_and_rest();
    CHECK(rig.heats());
    rig.passes(3'600);
    CHECK(rig.heats());
    const BurnerReport report = rig.controller.burner_report();
    CHECK_FALSE(report.is_on);
    CHECK((report.now_s > 0) == !is_left_out);
    CHECK(report.day.hours == (is_left_out ? 0 : 1));
    CHECK(report.day.heating_starts == (is_left_out ? 0 : 1));
}

}  // namespace
