#pragma once

#include <cstdint>
#include <optional>

#include "ot_simulation.h"

namespace ot3::test {

/// Notes in the run without the fixes whether the condition of each fix has ever been true.
class Conditions {
public:
    /// After each step.
    void look_at(Simulation& original);

    bool never = false;                   // B11: changes nothing in the link
    bool wrap_is_near = false;            // B01
    bool boost_is_over_for_long = false;  // B07
    bool steady_value_blocked = false;    // B10
    bool no_room_value_yet = false;       // B13
    bool low_ch_limit = false;            // B17
    bool dhw_is_off = false;              // B18
    bool ch_limit_was_removed = false;    // B79
    bool value_was_invalid = false;       // B80
    bool boost_is_lower = false;          // B82
    bool impossible_modulation = false;   // B108
    bool limit_was_not_heard = false;     // B145
    bool dhw_range_matters = false;       // B146
    bool silent_for_49_days = false;      // B83

private:
    void look_at_ch_limit(Simulation& original);
    void look_at_max_modulation(const Simulation& original, bool is_repeated);
    void look_at_dhw_range(Simulation& original);

    std::optional<std::uint32_t> boost_end_ms_;
    std::uint64_t silent_since_ms_ = 0;
    std::uint64_t now_ms_ = 0;
    std::uint32_t last_clock_ms_ = 0;
    bool is_started_ = false;
    bool room_was_known_ = false;
    bool ch_limit_was_written_ = false;
    bool max_modulation_waits_ = false;  // for an answer to ID 14
    std::optional<link::DhwRange> dhw_range_;
};

}  // namespace ot3::test
