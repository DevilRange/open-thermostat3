// Both halves of the core with any settings, temperatures and bytes from the UART, also across restarts.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "accepted.h"
#include "control_rig.h"
#include "fuzz_check.h"
#include "fuzz_settings.h"
#include "ot3/stm_messages.h"
#include "stm32_bytes.h"
#include "thermostat_core.h"

namespace {

using ot3::Deviations;
using ot3::test::Accepted;
using ot3::test::any_float;
using ot3::test::CoreInput;
using ot3::test::require;
using ot3::test::Stm32Bytes;
using ot3::test::ThermostatCore;

// Cooling is not counted: it also needs an answer of the boiler that it can cool. fuzz_control_core gets there.
Accepted heating("heating asked for");

/// The core with its input, and the bytes that are on their way.
struct World {
    explicit World(FuzzedDataProvider& input)
        : all_fixes(input.ConsumeBool()),
          deviations(all_fixes ? Deviations{} : ot3::test::some_deviations(input)),
          now_ms(input.ConsumeIntegral<std::uint32_t>()) {
        restart();
    }

    void restart() {
        const ot3::test::Kept kept = core ? core->kept() : ot3::test::Kept{};
        core = std::make_unique<ThermostatCore>(deviations, kept, now_ms, builtin, hybrid);
    }

    void step(std::uint32_t step_ms) {
        now_ms += step_ms;
        input.now_ms = now_ms;
        input.from_stm32 = to_thermostat;
        to_stm32.clear();
        core->step(input, to_stm32);
        to_thermostat.clear();
        input.settings_changed = false;
        input.pushed_room_c.reset();
        input.pushed_outside_c.reset();
        input.weather_c.reset();
    }

    bool all_fixes;
    Deviations deviations;
    std::uint32_t now_ms;
    CoreInput input;
    std::vector<std::uint8_t> to_thermostat;
    std::vector<std::uint8_t> to_stm32;
    ot3::test::FakeBuiltin builtin;
    ot3::test::FakeHybrid hybrid;
    std::unique_ptr<ThermostatCore> core;
};

void send_bytes(FuzzedDataProvider& input, World& world) {
    if (input.ConsumeBool()) {
        world.to_thermostat = input.ConsumeBytes<std::uint8_t>(input.ConsumeIntegralInRange<std::size_t>(0, 40));
        return;
    }
    const auto word = input.ConsumeIntegral<std::uint32_t>();
    world.to_thermostat = input.ConsumeBool()
                              ? Stm32Bytes::answer(word, ot3::link::answer_status::kSuccess)
                              : Stm32Bytes::sensor_report(any_float(input), static_cast<std::uint16_t>(word));
}

void send_values(FuzzedDataProvider& input, World& world) {
    world.input.pushed_room_c = any_float(input);
    world.input.pushed_outside_c = any_float(input);
    world.input.weather_c = any_float(input);
    world.input.network = input.ConsumeBool();
    world.input.unix_time_s = input.ConsumeIntegral<std::uint32_t>();
    world.input.time = {.valid = input.ConsumeBool(),
                        .weekday = input.ConsumeIntegral<std::uint8_t>(),
                        .hour = input.ConsumeIntegral<std::uint8_t>(),
                        .day_of_year = input.ConsumeIntegral<std::uint16_t>()};
}

void change_something(FuzzedDataProvider& input, World& world) {
    ot3::control::ControlSettings& settings = world.input.settings;
    world.input.settings_changed = true;
    switch (input.ConsumeIntegralInRange<int>(0, 6)) {
        case 0:
            ot3::test::change_heating(input, settings.heating);
            break;
        case 1:
            ot3::test::change_sensors(input, settings.sensors);
            break;
        case 2:
            ot3::test::change_hot_water(input, settings.hot_water);
            break;
        case 3:
            world.restart();
            break;
        case 4:
            send_values(input, world);
            break;
        default:
            send_bytes(input, world);
            break;
    }
}

/// Holds with any switches.
void check_always(const World& world) {
    const ot3::BoilerSide& boiler = world.core->boiler();
    const ot3::Requests requests = world.core->requests(world.now_ms);
    const bool lost = boiler.link().presence.is_lost(world.now_ms);
    require(!requests.heating || (boiler.controller().flow_setpoint() > ot3::kIdleFlowC && !lost));
    require(!requests.cooling || (boiler.link().boiler.cooling_supported && !lost));
    heating.count_if(requests.heating);
    require(world.to_stm32.empty() ||
            (world.to_stm32.front() == ot3::link::kFrameStart && world.to_stm32.back() == ot3::link::kFrameStop));
}

/// Holds with every fault corrected.
void check_repaired(const World& world) {
    const ot3::control::Controller& controller = world.core->boiler().controller();
    const ot3::Requests requests = world.core->requests(world.now_ms);
    const float flow_c = controller.flow_setpoint();
    require(std::isfinite(flow_c));
    // New limits reach the flow setpoint with the next control pass, within a second.
    const bool just_calculated = world.core->boiler().link().last_control_ms == world.now_ms;
    require(!just_calculated || (flow_c >= ot3::kIdleFlowC && flow_c <= static_cast<float>(controller.limits().cap())));
    require(!(requests.heating && requests.cooling));
    require(!std::isnan(world.core->kept().rtc_integral));
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    constexpr std::uint32_t kLongestStepMs = 0x8000'0000;
    FuzzedDataProvider input(data, size);
    World world(input);
    while (input.remaining_bytes() > 0) {
        change_something(input, world);
        world.step(input.ConsumeBool() ? 100 : input.ConsumeIntegralInRange<std::uint32_t>(0, kLongestStepMs));
        check_always(world);
        if (world.all_fixes) {
            check_repaired(world);
        }
    }
    return 0;
}
