#pragma once

/// What control and OpenTherm link agree on. Neither needs to know the other.
namespace ot3 {

/// "No heating" as a flow setpoint (spec 01, section 2).
inline constexpr float kIdleFlowC = 10.0F;

/// The bits of ID 0 (spec 01, 4.9). The control says what it wishes, the link grants what the boiler can do now.
struct Requests {
    bool heating = false;               ///< bit 0
    bool hot_water = false;             ///< bit 1
    bool cooling = false;               ///< bit 2
    bool outside_compensation = false;  ///< bit 3
    bool summer = false;                ///< bit 5
};

}  // namespace ot3
