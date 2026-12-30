#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>

#include "accepted.h"
#include "fuzz_check.h"
#include "hybrid_fixes.h"
#include "nothing_known.h"
#include "ot3/hybrid_algorithm.h"
#include "ot3/hybrid_inputs.h"
#include "ot3/hybrid_low_power.h"

// The Hybrid algorithm with settings and boiler data as they can come from outside: the server accepts every finite
// number as a setting (spec 04, 2.2), the boiler can send anything.

namespace {

using namespace ot3::hybrid;
using ot3::test::Accepted;
using ot3::test::require;

Accepted heat_asked_for("heat asked for");
Accepted calibration_begun("calibration begun");

/// Takes the input apart; gives zeros after its end.
class Source {
public:
    explicit Source(std::span<const std::uint8_t> data) : data_(data) {}
    [[nodiscard]] bool empty() const { return position_ >= data_.size(); }
    std::uint8_t byte() { return empty() ? std::uint8_t{0} : data_[position_++]; }
    std::uint16_t word() { return static_cast<std::uint16_t>(byte() | byte() << 8); }
    /// A number as the OpenTherm link delivers it, -128 to 128.
    float f88() { return static_cast<float>(static_cast<std::int16_t>(word())) / 256.0F; }
    /// Any finite number, usually one of a sensible size.
    float number() {
        const std::uint8_t kind = byte();
        if (kind % 4 != 0) {
            return f88();
        }
        const float value = any();
        return std::isfinite(value) ? value : 0.0F;
    }
    /// Any bits, NaN and infinity included.
    float any() { return std::bit_cast<float>(static_cast<std::uint32_t>(word()) << 16 | word()); }
    /// A stored value: a sensible one or any bits.
    float stored() { return byte() % 2 != 0 ? f88() : any(); }

private:
    std::span<const std::uint8_t> data_;
    std::size_t position_ = 0;
};

bool bit(std::uint8_t flags, unsigned number) {
    return (flags >> number & 1U) != 0;
}

HybridDeviations mixture(Source& source) {
    std::array<bool, sizeof(HybridDeviations)> switches{};
    for (bool& is_on : switches) {
        is_on = bit(source.byte(), 0);
    }
    return std::bit_cast<HybridDeviations>(switches);
}

Settings settings_from(Source& source) {
    Settings settings;
    for (float* setting :
         {&settings.flow_at_design_c, &settings.emitter_exponent, &settings.outside_filter_h,
          &settings.building_time_constant_h, &settings.trim_limit_k, &settings.trim_gain, &settings.fallback_kp,
          &settings.fallback_ki, &settings.release_degree_minutes, &settings.ramp_k_per_min,
          &settings.condensing_return_c, &settings.heating_limit_k, &settings.emitter_cap_c, &settings.boiler_floor_c,
          &settings.frost_room_c, &settings.ch_max_c}) {
        if (bit(source.byte(), 0)) {  // otherwise the default
            *setting = source.number();
        }
    }
    settings.min_burn_s = source.word();
    settings.min_off_s = source.word();
    settings.max_cycles_per_h = source.byte();
    const std::uint8_t flags = source.byte();
    settings.quick_setback = bit(flags, 0);
    settings.frost_protection = bit(flags, 1);
    settings.pulse_at_low_load = bit(flags, 2);
    settings.adapt_curve = bit(flags, 3);
    settings.detect_open_window = bit(flags, 4);
    settings.appliance = static_cast<Appliance>(flags >> 6);
    settings.emitter_base_c = emitter_base(settings.emitter_cap_c);
    return settings;
}

BoilerReadings readings_from(Source& source) {
    BoilerReadings readings{};
    readings.flow_c = source.f88();
    readings.return_c = source.f88();
    readings.modulation_percent = source.byte();
    readings.capacity_kw = source.byte();
    readings.min_modulation_percent = source.byte();
    const std::uint8_t flags = source.byte();
    readings.return_usable = bit(flags, 0);
    readings.pump_control_off = bit(flags, 1);
    readings.flame = bit(flags, 2);
    readings.ch_active = bit(flags, 3);
    readings.hot_water_active = bit(flags, 4);
    return readings;
}

/// Changes some of the inputs and lets time pass.
void change(Inputs& inputs, Source& source) {
    const std::uint8_t changes = source.byte();
    inputs.now_ms = inputs.now_ms + (bit(changes, 0) ? source.word() * 997U : 1000U);
    if (bit(changes, 1)) {
        inputs.room_c = bit(changes, 7) ? kNoValue : source.number();
    }
    if (bit(changes, 2)) {
        inputs.target_c = source.number();
    }
    if (bit(changes, 3)) {
        inputs.outside_c = bit(changes, 7) ? kNoValue : source.number();
    }
    if (bit(changes, 4)) {
        inputs.boiler = boiler_sample(readings_from(source));
    }
    if (bit(changes, 5)) {
        const std::uint8_t flags = source.byte();
        inputs.heating_enabled = bit(flags, 0);
        inputs.heat_pump_likely = bit(flags, 1);
        inputs.sensor_failed = bit(flags, 2);
        inputs.hour = static_cast<std::int8_t>((flags >> 3) % 25 - 1);
        inputs.room_sensor = bit(flags, 1) ? RoomSensorNumber(source.byte()) : inputs.room_sensor;
    }
}

void check(const Result& result, const Inputs& inputs) {
    const Decision& decision = result.decision;
    require(decision.state <= State::Defrost);
    require(!decision.heat || decision.flow_c > kFlowOffC);
    heat_asked_for.count_if(decision.heat);
    require(decision.degree_minutes >= -200.0F && decision.degree_minutes <= 50.0F);
    require(inputs.heating_enabled || !decision.heat || decision.state == State::Frost);
    const bool off =
        decision.state == State::Idle || decision.state == State::OffLock || decision.state == State::PulseOff;
    require(!off || (!decision.heat && decision.flow_c == kFlowOffC));
    require(flow_setpoint(decision) >= kFlowOffC);  // never NaN
    require(!known(decision.duty_percent) || (decision.duty_percent >= 0.0F && decision.duty_percent <= 100.0F));
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    Source source({data, size});
    Settings settings = settings_from(source);
    // The firmware's behaviour, the original's, or any mixture of the two.
    const std::uint8_t kind = source.byte();
    HybridDeviations deviations = kind % 4 == 0 ? ot3::test::kHybridOriginal : HybridDeviations{};
    if (kind % 4 == 1) {
        deviations = mixture(source);
    }
    Algorithm algorithm(settings, deviations);
    LearnedValues learned;
    learned.design_flow_c = source.stored();
    learned.trim_integral_k = source.stored();
    learned.steady_flow_c = source.stored();
    learned.lowest_flow_c = source.stored();
    learned.demand_hours = source.stored();
    algorithm.restore(learned);

    LowPower low_power(deviations);
    ModulationLimit limit;
    Inputs inputs = ot3::test::kNoInputs;
    inputs.now_ms = source.word() * 65537U;
    while (!source.empty()) {
        change(inputs, source);
        const std::uint8_t repeat = source.byte();
        if (repeat == 0xFF) {
            settings = settings_from(source);
            algorithm.apply(settings);
        }
        for (int i = 0; i <= repeat; ++i) {
            if (repeat % 32 == 2) {  // another algorithm heats
                algorithm.skip(inputs.now_ms);
            } else {
                check(algorithm.step(inputs), inputs);
            }
            inputs.now_ms = inputs.now_ms + 1000;
        }
        const CalibrationInput calibration{
            inputs.now_ms,       inputs.boiler.flow_c,    inputs.boiler.modulation_percent,
            inputs.boiler.flame, inputs.boiler.ch_active, inputs.boiler.hot_water_active,
            inputs.sensor_failed};
        if (repeat % 16 == 1) {
            (void)low_power.start_calibration(calibration, false, limit);
            calibration_begun.count_if(low_power.calibrating());
        }
        if (repeat % 16 == 3) {
            algorithm.reset_learned();
            algorithm.forget_learned_flow();
        }
        (void)low_power.step_calibration(calibration, limit);
        (void)low_power.hold_while_pulsing(algorithm.result().decision.state == State::PulseOn, limit);
        require(!low_power.calibrating() || (limit.max_percent == 0 && limit.always_sent));
    }
    low_power.cancel_calibration(limit);
    (void)low_power.hold_while_pulsing(false, limit);
    require(limit.max_percent == ModulationLimit{}.max_percent && !limit.always_sent);
    require(!deviations.low_power_respects_cap || low_power.calibration_flow_c(settings) >= kFlowOffC);
    require(!deviations.low_power_respects_cap || settings.ch_max_c < kFlowOffC ||
            low_power.pulse_flow_c(settings) >= kFlowOffC);
    return 0;
}
