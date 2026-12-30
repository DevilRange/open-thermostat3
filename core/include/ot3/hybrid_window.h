#pragma once

#include <cstdint>

#include "ot3/hybrid_deviations.h"
#include "ot3/hybrid_pass.h"
#include "ot3/hybrid_settings.h"
#include "ot3/hybrid_time_mark.h"

namespace ot3::hybrid {

/// Takes a quickly falling room temperature for an open window (spec 04, 4.8).
class WindowDetector {
public:
    explicit WindowDetector(const HybridDeviations& deviations)
        : needs_real_drop_(deviations.window_needs_real_drop),
          waits_after_new_sensor_(deviations.window_waits_after_new_sensor) {}

    void step(const Pass& pass, const Settings& settings);
    [[nodiscard]] bool open(std::uint32_t now_ms) const { return open_until_.is_ahead(now_ms); }

    void clear_if_ended(std::uint32_t now_ms) { open_until_.clear_if_passed(now_ms); }

private:
    [[nodiscard]] bool waits(const Pass& pass) const { return waits_after_new_sensor_ && pass.new_sensor; }
    void forget_drops();
    void count_drop(const Pass& pass);

    bool needs_real_drop_;
    bool waits_after_new_sensor_;

    float reference_c_ = kNoValue;
    TimeMark reference_time_;
    TimeMark open_until_;
    float room_before_drops_c_ = kNoValue;
    std::uint8_t drops_ = 0;
};

}  // namespace ot3::hybrid
