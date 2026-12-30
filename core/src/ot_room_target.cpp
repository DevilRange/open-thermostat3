#include "ot3/ot_room_target.h"

#include <cmath>

namespace ot3::link {

namespace {

constexpr float kMaxRemoteSetpointC = 30.0F;
constexpr std::uint8_t kTimesInARow = 3;
constexpr double kChangeK = 0.1;  // compared in double precision
constexpr float kUserChangeK = 0.1F;
constexpr std::uint8_t kUserMayOverrule = 0b11;  // bit 0: change by hand, bit 1: change by the program

// Differences in single precision: 21.1 - 21.0 counts as more than 0.1 (spec 02, 4.11). False if one of them is NaN.
bool target_has_moved(float a_c, float b_c) {
    return static_cast<double>(std::fabs(a_c - b_c)) > kChangeK;
}
bool user_has_changed(float a_c, float b_c) {
    return std::fabs(a_c - b_c) > kUserChangeK;
}

}  // namespace

void RoomTarget::on_remote_setpoint(float value_c) {
    const float setpoint_c = value_c < 0.0F || value_c > kMaxRemoteSetpointC ? 0.0F : value_c;
    if (setpoint_c != remote_.last_c) {
        remote_.last_c = setpoint_c;
        remote_.count = 1;
    } else if (remote_.count < kTimesInARow) {
        ++remote_.count;
    }
    if (remote_.count == kTimesInARow && setpoint_c != remote_.cancelled_c) {
        remote_.active_c = setpoint_c;
        remote_.cancelled_c = std::numeric_limits<float>::quiet_NaN();
    }
}

bool RoomTarget::update(float own_setpoint_c) {
    if (!std::isnan(own_setpoint_c)) {
        const bool user_may_overrule = (remote_.function & kUserMayOverrule) != 0;
        if (remote_.active_c > 0.0F && user_may_overrule && user_has_changed(own_setpoint_c, previous_own_c_)) {
            remote_.cancelled_c = remote_.active_c;
            remote_.active_c = 0.0F;
        }
        previous_own_c_ = own_setpoint_c;
    }
    const float new_target_c = remote_.active_c > 0.0F ? remote_.active_c : own_setpoint_c;
    if (std::isnan(new_target_c)) {
        return false;
    }
    const bool moved = target_has_moved(new_target_c, target_c_);
    target_c_ = new_target_c;
    return moved;
}

}  // namespace ot3::link
