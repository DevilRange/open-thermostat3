#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>

#include "ot3/hybrid_algorithm.h"
#include "ot3/hybrid_low_power.h"

namespace ot3::test {

/// A house with a gas boiler, one step per second: 150 W/K, a time constant of 25 h, radiators that hold it at -10 degC
/// with 55 degC water. Rough, but the same input always gives the same result.
class House {
public:
    /// What disturbs the house from outside.
    struct Conditions {
        float outside_c = 5.0F;
        float window_w_per_k = 0.0F;  ///< additional loss
        float sun_w = 0.0F;           ///< through the windows
        bool hot_water = false;       ///< somebody has a shower
    };

    float heat_capacity_j_per_k = 13'500'000.0F;
    float emitter_w = 4'500.0F;                    ///< with water 35 K warmer than the room
    std::uint8_t lowest_modulation_reported = 15;  ///< some boilers send 131 or 150 at their lowest power
    int longest_burn_s = 0;                        ///< the burner goes out for a minute after that time; 0 = never

    explicit House(float room_c) : room_c_(room_c), water_c_(room_c + 5.0F) {}

    /// `flow_c`: the setpoint sent, 10 for no heating. `limit`: ID 14.
    void step(float flow_c, const hybrid::ModulationLimit& limit, const Conditions& conditions) {
        constexpr float kLargestW = 24'000.0F;
        constexpr float kSmallestW = 3'600.0F;
        constexpr float kWaterJPerK = 260'000.0F;
        constexpr float kLossWPerK = 150.0F;

        is_heating_ = flow_c > hybrid::kFlowOffC;
        hot_water_ = conditions.hot_water;
        const float target_c = hot_water_ ? 65.0F : flow_c;
        const bool wanted = is_heating_ || hot_water_;
        burn_s_ = flame_ ? burn_s_ + 1 : 0;
        pause_s_ = longest_burn_s > 0 && burn_s_ >= longest_burn_s ? 60 : std::max(pause_s_ - 1, 0);
        flame_ = wanted && pause_s_ == 0 && water_c_ < target_c + (flame_ ? 5.0F : -3.0F);
        const float highest_w = limit.max_percent < 100 && limit.always_sent
                                    ? std::max(kSmallestW, kLargestW * static_cast<float>(limit.max_percent) / 100.0F)
                                    : kLargestW;
        power_w_ = flame_ ? std::clamp((target_c + 2.0F - water_c_) * 1500.0F, kSmallestW, highest_w) : 0.0F;
        modulation_ = 100.0F * power_w_ / kLargestW;

        const float lift_k = std::max(water_c_ - room_c_, 0.0F);
        const float emitted_w = (hot_water_ ? 0.1F : 1.0F) * emitter_w * std::pow(lift_k / 35.0F, 1.25F);
        const float drawn_w = hot_water_ ? 15'000.0F : 0.0F;
        water_c_ += (power_w_ - emitted_w - drawn_w * std::min(1.0F, lift_k / 30.0F)) / kWaterJPerK;
        const float loss_w = (kLossWPerK + conditions.window_w_per_k) * (room_c_ - conditions.outside_c);
        room_c_ += (emitted_w + conditions.sun_w - loss_w) / heat_capacity_j_per_k;
    }

    [[nodiscard]] float room_c() const { return room_c_; }
    [[nodiscard]] bool flame() const { return flame_; }

    [[nodiscard]] hybrid::BoilerReadings readings() const {
        hybrid::BoilerReadings readings{};
        readings.flow_c = std::round(water_c_ * 10.0F) / 10.0F;
        readings.return_c = readings.flow_c - 0.25F * std::max(water_c_ - room_c_, 0.0F);
        readings.return_usable = true;
        const bool is_lowest = flame_ && modulation_ < 15.1F;
        readings.modulation_percent = is_lowest ? lowest_modulation_reported : static_cast<std::uint8_t>(modulation_);
        readings.capacity_kw = 24;
        readings.min_modulation_percent = 15;
        readings.flame = flame_;
        readings.ch_active = is_heating_;
        readings.hot_water_active = hot_water_;
        return readings;
    }

private:
    float room_c_;
    float water_c_;
    float power_w_ = 0.0F;
    float modulation_ = 0.0F;
    int burn_s_ = 0;
    int pause_s_ = 0;
    bool flame_ = false;
    bool is_heating_ = false;
    bool hot_water_ = false;
};

}  // namespace ot3::test
