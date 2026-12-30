#pragma once

#include <cstdint>

#include "ot3/hybrid_math.h"
#include "ot3/hybrid_time_mark.h"

namespace ot3::hybrid {

/// Recognises the defrosting of a heat pump by a sudden drop of the flow temperature (spec 04, 4.10, step 7).
class DefrostDetector {
public:
    /// To be called while the appliance is a heat pump. `heating`: normal operation with the burner on.
    void watch(std::uint32_t now_ms, float flow_c, bool heating);
    [[nodiscard]] bool active(std::uint32_t now_ms) const { return until_.is_ahead(now_ms); }
    void clear_if_ended(std::uint32_t now_ms) { until_.clear_if_passed(now_ms); }

private:
    float reference_c_ = kNoValue;
    std::uint32_t reference_ms_ = 0;
    TimeMark until_;
};

}  // namespace ot3::hybrid
