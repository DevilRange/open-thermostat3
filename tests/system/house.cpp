#include "house.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "noise.h"

namespace ot3::sim {

namespace {

constexpr double kHoursPerDay = 24.0;
constexpr double kWarmestHour = 15.0;
constexpr double kNoon = 13.0;
constexpr double kDaylightHours = 10.0;
constexpr double kStrongestSunW = 700.0;
constexpr std::int64_t kWeatherPeriodMs = 9 * kHourMs;
constexpr std::int64_t kCloudPeriodMs = 40 * kMinuteMs;

constexpr double kAirJPerK = 4.0e6;
constexpr double kWallsJPerK = 30.0e6;
constexpr double kAirToWallsWPerK = 600.0;
constexpr double kPeopleW = 200.0;
constexpr double kOpenWindowWPerK = 350.0;
constexpr double kShareLostByAir = 0.45;  // draughts and glass; the rest goes through the walls

}  // namespace

Weather weather_at(std::uint64_t seed, std::int64_t now_ms, double hour_of_day, const Knobs& knobs) {
    const double turn = 2.0 * std::numbers::pi * (hour_of_day - kWarmestHour) / kHoursPerDay;
    const double height = std::cos(std::numbers::pi * (hour_of_day - kNoon) / kDaylightHours);
    const bool is_day = std::abs(hour_of_day - kNoon) < kDaylightHours / 2.0;
    const double clear_sky = 0.5 + 0.5 * random_drift(seed, Stream::Clouds, now_ms, kCloudPeriodMs);
    return {.outside_c = knobs[Knob::OutsideMeanC] + knobs[Knob::OutsideSwingK] * std::cos(turn) +
                         knobs[Knob::OutsideDriftK] * random_drift(seed, Stream::Weather, now_ms, kWeatherPeriodMs),
            .sun_w = is_day ? kStrongestSunW * std::max(0.0, height) * clear_sky : 0.0};
}

void House::advance(double seconds, const Conditions& conditions) {
    const double air_loss =
        conditions.loss_w_per_k * kShareLostByAir + (conditions.window_open ? kOpenWindowWPerK : 0.0);
    const double wall_loss = conditions.loss_w_per_k * (1.0 - kShareLostByAir);
    const double to_walls_w = kAirToWallsWPerK * (air_c_ - walls_c_);
    const double air_w = conditions.heating_w + conditions.weather.sun_w + kPeopleW - to_walls_w -
                         air_loss * (air_c_ - conditions.weather.outside_c);
    const double walls_w = to_walls_w - wall_loss * (walls_c_ - conditions.weather.outside_c);
    air_c_ += air_w * seconds / kAirJPerK;
    walls_c_ += walls_w * seconds / kWallsJPerK;
}

}  // namespace ot3::sim
