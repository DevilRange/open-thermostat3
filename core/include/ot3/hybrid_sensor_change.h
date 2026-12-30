#pragma once

#include <cstdint>
#include <optional>

#include "ot3/hybrid_inputs.h"

namespace ot3::hybrid {

/// Another sensor measures the room: what it says may jump, although the room did not change. The detection of an open
/// window (spec 04, H2) and the learning (F01, no. 6) wait meanwhile.
class SensorChange {
public:
    /// To be called in every pass. Returns true in the first 5 minutes with another sensor than before.
    [[nodiscard]] bool step(std::uint32_t now_ms, RoomSensorNumber sensor);

private:
    std::optional<RoomSensorNumber> sensor_;
    bool is_new_ = false;
    std::uint32_t changed_ms_ = 0;
};

}  // namespace ot3::hybrid
