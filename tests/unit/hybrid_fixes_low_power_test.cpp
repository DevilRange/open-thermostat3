#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <initializer_list>

#include "hybrid_fixes.h"
#include "ot3/hybrid_low_power.h"
#include "ot3/hybrid_result.h"

// The fixes of HybridDeviations in the calibration and in "maximum modulation 0", each against the original.

namespace {

using namespace ot3::hybrid;
using doctest::Approx;
using ot3::test::hybrid_with;
using ot3::test::kHybridOriginal;
using Fixes = HybridDeviations;

/// A calibration with a boiler that burns for the heating.
struct Run {
    explicit Run(const HybridDeviations& deviations) : low_power(deviations) {
        input.now_ms = 1000;
        input.flow_c = 45.0F;
        input.modulation_percent = 5.0F;
        input.flame = true;
        input.ch_active = true;
        CHECK(low_power.start_calibration(input, false, limit));
    }
    CalibrationStep pass(int seconds) {
        for (int i = 0; i < seconds && low_power.calibrating(); ++i) {
            input.now_ms += 1000;
            last = low_power.step_calibration(input, limit);
        }
        return last;
    }
    LowPower low_power;
    ModulationLimit limit{85, false};
    CalibrationInput input{};
    CalibrationStep last = CalibrationStep::Running;
};

TEST_CASE("hybrid B77f: a limit stored during a calibration does not disturb it, and acts afterwards") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        Run run(is_fixed ? hybrid_with({&Fixes::new_limit_waits}) : kHybridOriginal);
        run.pass(100);
        run.low_power.change_limit({60, true}, run.limit);
        CHECK(run.limit.max_percent == (is_fixed ? 0 : 60));
        CHECK(run.limit.always_sent);
        CHECK(run.pass(1000) == CalibrationStep::Found);
        CHECK(run.limit.max_percent == (is_fixed ? 60 : 85));
        CHECK(run.limit.always_sent == is_fixed);
        run.low_power.change_limit({70, false}, run.limit);
        CHECK(run.limit.max_percent == 70);  // at once when nothing is held
    }
}

TEST_CASE("hybrid B77f: the same while pulsing") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        LowPower low_power(is_fixed ? hybrid_with({&Fixes::new_limit_waits}) : kHybridOriginal);
        ModulationLimit limit{85, false};
        CHECK(low_power.hold_while_pulsing(true, limit));
        low_power.change_limit({60, false}, limit);
        CHECK(low_power.hold_while_pulsing(true, limit));
        CHECK(limit.max_percent == 0);
        CHECK_FALSE(low_power.hold_while_pulsing(false, limit));
        CHECK(limit.max_percent == (is_fixed ? 60 : 85));
    }
}

TEST_CASE("hybrid B107: hot water at full power does not mark the boiler") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        Run run(is_fixed ? hybrid_with({&Fixes::calibration_needs_heating_flame}) : kHybridOriginal);
        run.pass(200);
        run.input.hot_water_active = true;
        run.input.modulation_percent = 100.0F;
        CHECK(run.pass(100) == (is_fixed ? CalibrationStep::Running : CalibrationStep::LimitIgnored));
    }
}

TEST_CASE("hybrid B107: a steady flow temperature of hot water is no result") {
    for (const bool is_fixed : {false, true}) {
        CAPTURE(is_fixed);
        Run run(is_fixed ? hybrid_with({&Fixes::calibration_needs_heating_flame}) : kHybridOriginal);
        SUBCASE("hot water") {
            run.input.hot_water_active = true;
        }
        SUBCASE("the boiler heats something else") {
            run.input.ch_active = false;
        }
        run.input.flow_c = 70.0F;
        CHECK(run.pass(450) == (is_fixed ? CalibrationStep::Running : CalibrationStep::Found));
        CHECK(known(run.low_power.lowest_flow_c()) == !is_fixed);
        if (is_fixed) {  // it goes on when the heating is back
            run.input.hot_water_active = false;
            run.input.ch_active = true;
            run.input.flow_c = 44.0F;
            CHECK(run.pass(200) == CalibrationStep::Found);
            CHECK(run.low_power.lowest_flow_c() == 44.0F);
        }
    }
}

TEST_CASE("hybrid B108: a modulation above 100 % is not known") {
    const HybridDeviations fixed = hybrid_with({&Fixes::impossible_modulation_is_unknown});
    for (const float percent : {131.0F, 150.0F, 101.0F}) {
        CAPTURE(percent);
        Run original(kHybridOriginal);
        original.input.modulation_percent = percent;
        CHECK(original.pass(400) == CalibrationStep::LimitIgnored);
        Run run(fixed);
        run.input.modulation_percent = percent;
        CHECK(run.pass(1000) == CalibrationStep::Found);
    }
    Run full(fixed);
    full.input.modulation_percent = 100.0F;
    CHECK(full.pass(400) == CalibrationStep::LimitIgnored);
}

TEST_CASE("hybrid B109: the calibration and the pulses stay below the cap of the emitters") {
    const LowPower original(kHybridOriginal);
    const LowPower fixed(hybrid_with({&Fixes::low_power_respects_cap}));
    Settings settings;
    for (const float cap_c : {0.0F, 40.0F, 60.0F}) {
        CAPTURE(cap_c);
        settings.emitter_cap_c = cap_c;
        CHECK(original.calibration_flow_c(settings) == 65.0F);
        CHECK(original.pulse_flow_c(settings) == 80.0F);
        CHECK(fixed.calibration_flow_c(settings) == (cap_c > 0.0F ? std::min(65.0F, cap_c) : 65.0F));
        CHECK(fixed.pulse_flow_c(settings) == (cap_c > 0.0F ? std::min(80.0F, cap_c) : 80.0F));
    }
    settings.emitter_cap_c = 8.0F;  // allows no heat at all
    CHECK(fixed.calibration_flow_c(settings) == kFlowOffC);
    CHECK(fixed.pulse_flow_c(settings) == kFlowOffC);
    settings.emitter_cap_c = 40.0F;
    settings.ch_max_c = 5.0F;  // the server accepts it
    CHECK(fixed.pulse_flow_c(settings) == kFlowOffC);
}

/// A boiler that takes no notice of ID 14: it holds the setpoint, a little above it, at a modulation that the check
/// does not find suspicious.
float result_with_ignoring_boiler(const Settings& settings) {
    constexpr float kAboveSetpointK = 0.4F;
    Run run{HybridDeviations{}};
    run.input.modulation_percent = 45.0F;
    while (run.low_power.calibrating()) {
        const float setpoint = std::min(run.low_power.calibration_flow_c(settings), settings.ch_max_c);
        run.input.flow_c += (setpoint + kAboveSetpointK - run.input.flow_c) / 60.0F;
        run.pass(1);
    }
    CHECK(run.last == CalibrationStep::Found);
    return run.low_power.lowest_flow_c();
}

TEST_CASE("hybrid B107, design decision 27: a boiler that ignores the limit gets the setpoint, as in the original") {
    Settings settings;
    CHECK(result_with_ignoring_boiler(settings) == Approx(65.4).epsilon(0.005));
    settings.ch_max_c = 56.0F;
    CHECK(result_with_ignoring_boiler(settings) == Approx(56.4).epsilon(0.005));
    settings.emitter_cap_c = 40.0F;
    CHECK(result_with_ignoring_boiler(settings) == Approx(40.4).epsilon(0.005));
}

}  // namespace
