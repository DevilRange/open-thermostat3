#pragma once

#include <cstdint>
#include <limits>

namespace ot3::link {

/// Room setpoint imposed from the boiler's side (IDs 9 and 100).
struct RemoteOverride {
    float active_c = 0.0F;                                        ///< in force; 0 = none
    float last_c = -1.0F;                                         ///< value received last
    std::uint8_t count = 0;                                       ///< how often it came in a row, at most 3
    float cancelled_c = std::numeric_limits<float>::quiet_NaN();  ///< overruled by the user, not taken again
    std::uint8_t function = 0;                                    ///< low byte of ID 100
};

/// Chooses between the user's room setpoint and the remote one (spec 02, 4.11).
class RoomTarget {
public:
    /// ID 9. The value becomes active when it has come three times in a row.
    void on_remote_setpoint(float value_c);

    /// ID 100.
    void on_override_function(std::uint8_t flags) { remote_.function = flags; }

    /// Once in each pass, with the user's setpoint or NaN if it is unknown. Returns true if the target has moved by
    /// more than 0.1 K.
    [[nodiscard]] bool update(float own_setpoint_c);

    [[nodiscard]] float target_c() const { return target_c_; }
    [[nodiscard]] const RemoteOverride& remote() const { return remote_; }

private:
    RemoteOverride remote_;
    float target_c_ = 0.0F;
    float previous_own_c_ = std::numeric_limits<float>::quiet_NaN();
};

}  // namespace ot3::link
