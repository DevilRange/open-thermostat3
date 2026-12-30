// The whole control core with any temperatures, settings and times. The rules of decision 0006, no. 4, hold in every
// pass.
#include <fuzzer/FuzzedDataProvider.h>

#include <cmath>
#include <cstddef>
#include <cstdint>

#include "accepted.h"
#include "control_rig.h"
#include "fuzz_check.h"
#include "fuzz_settings.h"

namespace {

using namespace ot3::control;
using ot3::Deviations;
using ot3::test::Accepted;
using ot3::test::any_float;
using ot3::test::change_heating;
using ot3::test::change_hot_water;
using ot3::test::change_sensors;
using ot3::test::ControlRig;
using ot3::test::require;
using ot3::test::some_deviations;

Accepted heating("heating asked for");
Accepted cooling("cooling asked for");

void disturb_link(FuzzedDataProvider& input, ControlRig& rig) {
    rig.link_state.lost = input.ConsumeBool();
    rig.link_state.cooling_supported = input.ConsumeBool();
    rig.link_state.burn = {
        .flame = input.ConsumeBool(), .ch_active = input.ConsumeBool(), .dhw_active = input.ConsumeBool()};
    rig.link_state.boiler_fault = input.ConsumeBool();
    rig.link_state.status_is_old = input.ConsumeBool();
    rig.readings.early_start = input.ConsumeBool();
    rig.timing.room_target.on_remote_setpoint(any_float(input));
    rig.readings.boiler = {.value_c = any_float(input),
                           .valid = input.ConsumeBool(),
                           .usable = input.ConsumeBool(),
                           .has_sensor = input.ConsumeBool()};
    rig.controller.set_boiler_limits({.ch_upper_c = input.ConsumeIntegralInRange<std::uint8_t>(11, 100),
                                      .max_setpoint_c = input.ConsumeIntegralInRange<std::uint8_t>(11, 100)});
}

void disturb_temperatures(FuzzedDataProvider& input, ControlRig& rig) {
    rig.push_room(any_float(input));
    (void)rig.sensors.pushed_outside().push(rig.now_ms, any_float(input));
    rig.sensors.external().report(rig.now_ms, any_float(input));
    rig.builtin.connected = input.ConsumeBool();
    rig.builtin.temperature_c = input.ConsumeIntegralInRange<int>(-50, 149);
    rig.sensors.diyless_weather().take(rig.now_ms, any_float(input), any_float(input));
}

void disturb_algorithms(FuzzedDataProvider& input, ControlRig& rig) {
    rig.controller.restore_integral(any_float(input));
    rig.hybrid.calibration = input.ConsumeBool();
    rig.hybrid.flow_c = any_float(input);
}

void check_always(const ControlRig& rig) {
    const float flow_c = rig.controller.flow_setpoint();
    // The original lets a chMin that is not a number through; the fix of K05 does not.
    if (!std::isnan(rig.controller.limits().ch_min())) {
        require(std::isfinite(flow_c));
        require(flow_c >= 10.0F && flow_c <= static_cast<float>(rig.controller.limits().cap()));
    }
    require(rig.controller.limits().cap() <= 100);
    const PidBounds& bounds = rig.controller.pid().bounds();
    require(bounds.lower_c == 10.0F || (bounds.lower_c > 10.0F && bounds.lower_c <= bounds.upper_c - 5.0F));
    require(!rig.requests().heating || (flow_c > 10.0F && !rig.link_state.lost));
    require(!rig.requests().cooling || !rig.link_state.lost);
    heating.count_if(rig.requests().heating);
    cooling.count_if(rig.requests().cooling);
    const ProtectionState protection = rig.controller.burner_protection();
    require(!protection.is_held_back || (protection.is_on && flow_c == 10.0F));
}

void check_repaired(const ControlRig& rig) {
    require(!std::isnan(rig.controller.limits().ch_min()));
    const ot3::Requests requests = rig.requests();
    const Orders& orders = rig.sensors.orders();
    const HeatingMode mode = orders.heating.mode;
    const bool hybrid = rig.controller.algorithm_in_use() == Algorithm::Hybrid;
    require(!(requests.heating && requests.cooling));
    require(!requests.heating || mode == HeatingMode::Heat || mode == HeatingMode::Manual || hybrid);
    const bool without_sensor = orders.room.failed || !orders.room.valid;
    const bool may_heat =
        mode == HeatingMode::Manual || (mode == HeatingMode::Heat && orders.heating.heat_on_sensor_failure);
    require(!(requests.heating && without_sensor) || may_heat);
    require(!rig.controller.room().known() || std::isfinite(rig.controller.room().value()));
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    FuzzedDataProvider input(data, size);
    const bool all_fixes = input.ConsumeBool();
    const Deviations deviations = all_fixes ? Deviations{} : some_deviations(input);
    ControlRig rig(deviations, input.ConsumeIntegral<std::uint32_t>());
    while (input.remaining_bytes() > 0) {
        switch (input.ConsumeIntegralInRange<int>(0, 7)) {
            case 0:
                change_heating(input, rig.settings.heating);
                rig.change_settings();
                break;
            case 1:
                change_sensors(input, rig.settings.sensors);
                rig.change_settings();
                break;
            case 2:
                change_hot_water(input, rig.settings.hot_water);
                rig.change_settings();
                break;
            case 3:
                disturb_link(input, rig);
                break;
            case 4:
                disturb_algorithms(input, rig);
                break;
            default:
                disturb_temperatures(input, rig);
                break;
        }
        constexpr std::uint32_t kLongestStepMs = 0x8000'0000;
        const std::uint32_t step_ms =
            input.ConsumeBool() ? 1000 : input.ConsumeIntegralInRange<std::uint32_t>(0, kLongestStepMs);
        rig.pass(step_ms);
        if (step_ms < 1000) {
            continue;  // new limits and modes reach the flow setpoint with the next control pass, within a second
        }
        check_always(rig);
        if (all_fixes) {
            check_repaired(rig);
        }
    }
    return 0;
}
