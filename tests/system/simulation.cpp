#include "simulation.h"

#include <sstream>

namespace ot3::sim {

Simulation::Simulation(const Scenario& scenario, const MakeThermostat& make, const MemoryFixes& memory)
    : world_(scenario), thermostat_(make()), rules_(memory) {}

void Simulation::tick() {
    world_.begin_tick();
    if (world_.thermostat_starts()) {
        thermostat_->start(world_.start_reason(), world_.input());
    }
    if (world_.thermostat_runs()) {
        to_stm32_.clear();
        thermostat_->step(world_.input(), to_stm32_);
        world_.take_uart(to_stm32_);
    }
    truth_ = world_.truth();
    state_ = world_.thermostat_runs() ? thermostat_->state() : ThermostatState{};
    rules_.check(truth_, state_);
    recorder_.add(truth_, state_, world_.boiler());
    world_.end_tick();
}

RunResult run(const Scenario& scenario, const MakeThermostat& make, bool stop_at_violation) {
    Simulation simulation{scenario, make};
    while (!simulation.finished() && !(stop_at_violation && !simulation.rules().violations().empty())) {
        simulation.tick();
    }
    const std::vector<Violation>& violations = simulation.rules().violations();
    return {.violations = violations,
            .summary = simulation.recorder().summary(),
            .last_minutes = violations.empty() ? std::string{} : simulation.recorder().table()};
}

std::string text_of(const std::vector<Violation>& violations) {
    std::ostringstream text;
    for (const Violation& violation : violations) {
        text << "after " << static_cast<double>(violation.at_ms) / static_cast<double>(kSecondMs)
             << " s: " << name_of(violation.rule) << ": " << violation.text << "\n";
    }
    return text.str();
}

}  // namespace ot3::sim
