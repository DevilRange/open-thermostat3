#pragma once

#include <optional>
#include <string>

#include "follower.h"
#include "level.h"
#include "recent_range.h"
#include "thermostat_port.h"
#include "truth.h"

namespace ot3::sim {

/// The part of MemoryRule about what Hybrid learns from the burner: steady water, water at the lowest power, and the
/// condensing guard (spec 04, 4.9 and 4.12). Worked out from the boiler. A new object after a restart.
class BurnerMemory {
public:
    BurnerMemory() = default;
    /// What a restart has brought back is there from the start on, also if Hybrid is asked for the first time later
    /// (spec 04b, 4.1).
    explicit BurnerMemory(const HybridMemory& restored);

    /// To be called in every tick in which Hybrid is asked. Empty if it can have come about in this way.
    [[nodiscard]] std::string check(const Truth& truth, const ThermostatState& state);

private:
    static constexpr double kNearK = 1.2;  // two steps of the guard

    void follow_return(const Truth& truth, const ThermostatState& state);
    [[nodiscard]] std::string check_burns(const Truth& truth, const ThermostatState& state);
    [[nodiscard]] std::string check_guard(const Truth& truth, const ThermostatState& state);
    void follow_hidden_guard(const Truth& truth, const ThermostatState& state, bool sinks, double step_k);
    [[nodiscard]] bool may_come_out_at(double guard_c) const;

    RecentRange water_c_;  // that the boiler may have told
    Follower steady_{1.5};
    Follower lowest_{1.5};
    Follower guard_{kNearK};
    RecentRange demands_c_;                      // of the last seconds
    RecentRange guard_begins_c_;                 // demands of the last minutes in which the guard may have begun
    std::optional<Temperatures> hidden_guard_;   // where it may be by now while the highest flow setpoint hides it
    Duration too_low_;                           // the guard, more than 8 K below the demand
    RecentRange return_now_c_;                   // the same
    std::optional<Temperatures> mean_return_;    // while it burns
    std::optional<Temperatures> unseen_return_;  // told while the judge did not look, before it has seen a burn
    std::int64_t looked_ms_ = -1;
};

}  // namespace ot3::sim
