#pragma once

#include "ot3/control_settings.h"
#include "ot3/deviations.h"

namespace ot3::control {

/// Smooths the room temperature, one step per control pass (spec 01, 4.3). It starts with the first value and is never
/// restarted, neither by a change of the source nor by a failure.
class RoomFilter {
public:
    explicit RoomFilter(const Deviations& deviations) : deviations_(deviations) {}

    /// Setting `roomTempFilter`, unchecked: a restored backup can hold any number.
    void set_factor(float factor);
    void step(float room_c);

    [[nodiscard]] bool known() const { return known_; }
    [[nodiscard]] float value() const { return filtered_c_; }  ///< 0 while not `known`

private:
    Deviations deviations_;
    float factor_ = defaults::kRoomFilterFactor;
    bool known_ = false;
    float filtered_c_ = 0.0F;
};

}  // namespace ot3::control
