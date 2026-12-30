#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "recorder.h"
#include "rules.h"
#include "scenario.h"
#include "thermostat_port.h"
#include "world.h"

namespace ot3::sim {

/// Makes a new thermostat with empty storage.
using MakeThermostat = std::function<std::unique_ptr<Thermostat>()>;

/// One thermostat in its own world, checked by the rules in every tick.
class Simulation {
public:
    Simulation(const Scenario& scenario, const MakeThermostat& make, const MemoryFixes& memory = {});

    [[nodiscard]] bool finished() const { return world_.finished(); }
    /// One tick. Afterwards truth(), state() and words describe it, until the next one.
    void tick();
    /// From now on in the room of the other simulation. The other one must stay alive and tick first.
    void share_room_of(const Simulation& other) { world_.live_in_house_of(other.world_); }

    [[nodiscard]] const Truth& truth() const { return truth_; }
    [[nodiscard]] const ThermostatState& state() const { return state_; }
    [[nodiscard]] const RuleBook& rules() const { return rules_; }
    [[nodiscard]] const Recorder& recorder() const { return recorder_; }

private:
    World world_;
    std::unique_ptr<Thermostat> thermostat_;
    std::vector<std::uint8_t> to_stm32_;
    Truth truth_;
    ThermostatState state_;
    RuleBook rules_;
    Recorder recorder_;
};

struct RunResult {
    std::vector<Violation> violations;
    Summary summary;
    std::string last_minutes;  ///< a table, only if a rule was broken
};

/// The whole scenario with one thermostat. Stops soon after the first broken rule if `stop_at_violation` is set.
[[nodiscard]] RunResult run(const Scenario& scenario, const MakeThermostat& make, bool stop_at_violation = false);

[[nodiscard]] std::string text_of(const std::vector<Violation>& violations);

}  // namespace ot3::sim
