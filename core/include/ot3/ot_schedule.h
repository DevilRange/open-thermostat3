#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "ot3/ot_capability.h"
#include "ot3/ot_data_id.h"

namespace ot3::link {

/// What the choice of the next data ID depends on, besides the capability map.
struct ScheduleConditions {
    bool boiler_fault = false;
    bool cooling_in_use = false;
    bool leave_out_max_modulation = false;
    bool leave_out_dhw_setpoint = false;
    bool leave_out_room_temperature = false;
};

/// The order in which data IDs are asked (spec 02, 4.8): nine slow IDs at the start, then rounds of status, boiler
/// temperature, flow setpoint and modulation with one slow ID each.
class Schedule {
public:
    [[nodiscard]] std::uint8_t next_id() const { return next_id_; }

    /// After each new word, before its answer is known.
    void advance(const ScheduleConditions& conditions, const CapabilityMap& capabilities);

private:
    [[nodiscard]] std::optional<std::uint8_t> take_wheel_entry(const ScheduleConditions& conditions,
                                                               const CapabilityMap& capabilities);
    [[nodiscard]] std::uint8_t take_slow_id(const CapabilityMap& capabilities);

    std::uint8_t next_id_ = data_id::kBoilerConfiguration;
    std::size_t slow_index_ = 1;
    std::size_t wheel_index_ = 0;
    bool is_starting_ = true;
};

}  // namespace ot3::link
