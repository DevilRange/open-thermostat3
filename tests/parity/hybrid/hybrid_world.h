#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>

#include "hybrid_fixes.h"
#include "hybrid_house.h"
#include "nothing_known.h"
#include "ot3/hybrid_algorithm.h"
#include "ot3/hybrid_low_power.h"

namespace ot3::test {

/// The Hybrid core with a house around it, wired as the firmware does it. One control pass per second.
struct World {
    World(const hybrid::Settings& used, const hybrid::HybridDeviations& deviations, std::uint32_t start_ms,
          float room_c)
        : settings(used), algorithm(used, deviations), low_power(deviations), house(room_c) {
        inputs.now_ms = start_ms;
        inputs.target_c = 20.0F;
        inputs.outside_c = conditions.outside_c;
        inputs.heating_enabled = true;
    }

    void pass() {
        pass_with(house.readings(), std::round((house.room_c() + sensor_error_k) * 10.0F) / 10.0F);
        house.step(flow_c, limit, conditions);
    }

    /// Without the house.
    void pass_with(const hybrid::BoilerReadings& readings, float room_c) {
        inputs.now_ms = inputs.now_ms + 1000;
        inputs.boiler = hybrid::boiler_sample(readings);
        inputs.room_c = room_c;
        calibration = {inputs.now_ms,  readings.flow_c,    static_cast<float>(readings.modulation_percent),
                       readings.flame, readings.ch_active, readings.hot_water_active,
                       false};
        if (low_power.step_calibration(calibration, limit) == hybrid::CalibrationStep::Found) {
            algorithm.set_lowest_flow(low_power.lowest_flow_c());
        }
        flow_c = std::min(wanted_flow(), settings.ch_max_c);
    }

    /// Everything that can be seen from outside, except the statistics.
    [[nodiscard]] std::array<std::uint32_t, 23> control_values() const {
        const hybrid::Result& result = algorithm.result();
        const hybrid::Decision& decision = result.decision;
        const hybrid::LearnedValues learned = algorithm.learned();
        return {bits_of(decision.flow_c),
                decision.heat,
                static_cast<std::uint32_t>(decision.state),
                bits_of(decision.degree_minutes),
                bits_of(decision.duty_percent),
                decision.heating_limited,
                decision.coasting,
                decision.condensing_guard,
                bits_of(result.curve_c),
                bits_of(result.trim_k),
                bits_of(result.outside_now_c),
                bits_of(result.outside_mean_c),
                result.on_fallback,
                result.window_open,
                result.reach_assist,
                bits_of(learned.design_flow_c),
                bits_of(learned.trim_integral_k),
                bits_of(learned.steady_flow_c),
                bits_of(learned.lowest_flow_c),
                bits_of(learned.demand_hours),
                bits_of(flow_c),
                limit.max_percent,
                limit.always_sent};
    }

    [[nodiscard]] std::array<std::uint32_t, 5> statistics_values() const {
        const hybrid::Statistics& statistics = algorithm.statistics();
        return {statistics.starts(), statistics.burn_minutes(), bits_of(statistics.mean_burn_s()),
                bits_of(statistics.cool_return_percent()), bits_of(statistics.room_error_k())};
    }

    hybrid::Settings settings;
    hybrid::Algorithm algorithm;
    hybrid::LowPower low_power;
    hybrid::ModulationLimit limit;
    hybrid::Inputs inputs = kNoInputs;
    hybrid::CalibrationInput calibration{};
    House house;
    House::Conditions conditions;
    float sensor_error_k = 0.0F;
    bool zero_while_pulsing = false;  ///< `pwmId14Zero`
    bool other_algorithm = false;
    float flow_c = hybrid::kFlowOffC;  ///< the setpoint sent

private:
    static std::uint32_t bits_of(float value) {
        return hybrid::known(value) ? std::bit_cast<std::uint32_t>(value) : 0x7FC0'0000U;
    }

    float wanted_flow() {
        if (other_algorithm || low_power.calibrating()) {
            constexpr float kOfOtherAlgorithmC = 40.0F;
            algorithm.skip(inputs.now_ms);
            return other_algorithm ? kOfOtherAlgorithmC : low_power.calibration_flow_c(settings);
        }
        const hybrid::Decision& decision = algorithm.step(inputs).decision;
        const bool held =
            low_power.hold_while_pulsing(zero_while_pulsing && decision.state == hybrid::State::PulseOn, limit);
        return held ? low_power.pulse_flow_c(settings) : hybrid::flow_setpoint(decision);
    }
};

}  // namespace ot3::test
