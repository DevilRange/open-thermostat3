#pragma once

#include <cstdint>

#include "scenario.h"

namespace ot3::sim {

struct Weather {
    double outside_c = 0.0;
    double sun_w = 0.0;  ///< heat from the sun through the windows
};

/// The weather depends only on seed, time and the three `outside_..` knobs.
[[nodiscard]] Weather weather_at(std::uint64_t seed, std::int64_t now_ms, double hour_of_day, const Knobs& knobs);

/// One heated zone with two masses: air with furniture, which follows within minutes to hours, and the walls, which
/// need days.
class House {
public:
    explicit House(double start_c) : air_c_(start_c), walls_c_(start_c) {}

    struct Conditions {
        double heating_w = 0.0;  ///< from the radiators
        Weather weather;
        double loss_w_per_k = 0.0;  ///< of the whole house, window closed
        bool window_open = false;
    };
    void advance(double seconds, const Conditions& conditions);

    [[nodiscard]] double air_c() const { return air_c_; }

private:
    double air_c_;
    double walls_c_;
};

}  // namespace ot3::sim
