#pragma once

#include <cstdint>

#include "ot3/hybrid_deviations.h"
#include "ot3/hybrid_pass.h"
#include "ot3/hybrid_time_mark.h"

namespace ot3::hybrid {

/// Follows the burns for the heating and learns from them (spec 04, 4.9). Hot water ends a burn here.
class BurnTracker {
public:
    explicit BurnTracker(const HybridDeviations& deviations)
        : hot_water_is_no_short_burn_(deviations.hot_water_is_no_short_burn),
          waits_after_new_sensor_(deviations.learning_waits_after_new_sensor) {}

    /// Returns true if a burn starts. `demand_c` and `last_flow_c` tell whether the boiler has settled.
    bool step(const Pass& pass, float demand_c, float last_flow_c);

    /// Hot water is being made, and what the burner and the water do does not count for the heating.
    [[nodiscard]] bool hot_water_interrupts(const Pass& pass) const {
        return hot_water_is_no_short_burn_ && pass.in.boiler.hot_water_active;
    }
    [[nodiscard]] std::uint32_t burn_ms(std::uint32_t now_ms) const { return burn_start_.elapsed_ms(now_ms); }
    /// A burn shorter than `min_burn_s` ended within the last 2 seconds.
    [[nodiscard]] bool short_burn_just_ended(std::uint32_t now_ms, std::uint32_t min_burn_s) const;
    /// The last two burns were shorter than a minute.
    [[nodiscard]] bool burns_very_short() const;
    /// Starts since the hour of counting began.
    [[nodiscard]] std::uint8_t starts_this_hour() const { return starts_; }

    [[nodiscard]] float return_mean_c() const { return return_mean_c_; }
    /// Flow temperature of settled operation, `steadyFlow`.
    [[nodiscard]] float steady_flow_c() const { return steady_flow_c_; }
    /// Estimated flow temperature at minimum output, `opv`.
    [[nodiscard]] float lowest_flow_c() const { return lowest_flow_c_; }
    /// kNoValue forgets the learned value.
    void set_steady_flow(float flow_c) { steady_flow_c_ = flow_c; }
    void set_lowest_flow(float flow_c) { lowest_flow_c_ = flow_c; }

private:
    void learn(const Pass& pass);

    bool hot_water_is_no_short_burn_;
    bool waits_after_new_sensor_;
    bool burning_ = false;
    TimeMark burn_start_;
    TimeMark burn_end_;
    std::uint32_t last_burn_s_ = 0;
    std::uint32_t burn_before_s_ = 0;
    TimeMark hour_start_;
    std::uint8_t starts_ = 0;
    float return_mean_c_ = kNoValue;
    float steady_flow_c_ = kNoValue;
    float lowest_flow_c_ = kNoValue;
};

}  // namespace ot3::hybrid
