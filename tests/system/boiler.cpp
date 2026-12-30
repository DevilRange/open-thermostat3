#include "boiler.h"

#include <algorithm>
#include <cmath>

namespace ot3::sim {

namespace {

constexpr double kExchangerK = 5.0;  // the boiler water is so much warmer than the hot water
constexpr double kPipeS = 20.0;      // time constant of the small amount of water in the boiler
constexpr double kCutOutK = 5.0;
constexpr double kFullPowerBelowK = 8.0;  // so far below the setpoint the burner gives everything
constexpr std::int64_t kForgetsAfterMs = kMinuteMs;

constexpr double kWaterJPerK = 420.0e3;  // about 100 l in boiler, pipes and radiators
constexpr double kPumpWPerK = 1160.0;    // 1000 l/h
constexpr double kRadiatorW = 7000.0;    // at 50 K above the room
constexpr double kRadiatorRatedK = 50.0;
constexpr double kRadiatorExponent = 1.3;

constexpr double kSecondsPerHour = 3600.0;
constexpr double kJoulePerKwh = 3.6e6;
constexpr double kWattPerKw = 1000.0;

}  // namespace

std::optional<HotWaterRange> hot_water_range(const Knobs& knobs) {
    constexpr double kHighestPossibleC = 100.0;
    constexpr double kUselessC = 30.0;
    constexpr double kHighestLowerBoundC = 60.0;
    const HotWaterRange range{.lowest_c = knobs[Knob::BoilerHotLowestC], .highest_c = knobs[Knob::BoilerHotHighestC]};
    const bool believable = range.lowest_c < range.highest_c && range.highest_c <= kHighestPossibleC &&
                            range.highest_c > kUselessC && range.lowest_c <= kHighestLowerBoundC;
    return believable ? std::optional{range} : std::nullopt;
}

double within(const std::optional<HotWaterRange>& range, double wanted_c) {
    return range ? std::clamp(wanted_c, range->lowest_c, range->highest_c) : wanted_c;
}

void choose_boiler(Scenario& scenario, const BoilerType& type) {
    scenario.at(0, Knob::BoilerLowestKw, type.lowest_kw)
        .at(0, Knob::BoilerWaitS, type.wait_s)
        .at(0, Knob::BoilerLowestC, type.lowest_c);
}

void Boiler::take_knobs(const Knobs& knobs) {
    if (knobs[Knob::BoilerMaxC] != knob_max_c_) {  // otherwise what the thermostat wrote with ID 57 stays
        knob_max_c_ = knobs[Knob::BoilerMaxC];
        max_setpoint_c_ = knob_max_c_;
    }
    upper_bound_c_ = knobs[Knob::BoilerUpperC];
    lowest_setpoint_c_ = knobs[Knob::BoilerLowestC];
    lowest_power_w_ = knobs[Knob::BoilerLowestKw] * kWattPerKw;
    rest_ms_ = std::llround(knobs[Knob::BoilerWaitS] * static_cast<double>(kSecondMs));
}

double Boiler::radiator_w(double room_c) const {
    const double above_room_k = water_c_ - room_c;
    if (above_room_k <= 0.0) {
        return 0.0;
    }
    return kRadiatorW * std::pow(above_room_k / kRadiatorRatedK, kRadiatorExponent);
}

double Boiler::spread_k() const {
    return making_hot_water_ ? 0.0 : power_w_ / kPumpWPerK;
}

double Boiler::burner_hours() const {
    return burner_s_ / kSecondsPerHour;
}

double Boiler::gas_kwh() const {
    return gas_j_ / kJoulePerKwh;
}

bool Boiler::wants_heating(std::int64_t now_ms, const Knobs& knobs) const {
    const bool forgotten = knobs.is_on(Knob::BoilerForgets) && now_ms - last_status_ms_ > kForgetsAfterMs;
    return heating_requested_ && !forgotten;
}

double Boiler::heating_power_w(std::int64_t now_ms) {
    const double setpoint_c =
        std::min({std::max(requested_flow_c_, lowest_setpoint_c_), max_setpoint_c_, upper_bound_c_});
    const double missing_k = setpoint_c - radiator_flow_c();
    if (missing_k < -kCutOutK) {
        rest_until_ms_ = now_ms + rest_ms_;
        return 0.0;
    }
    if (now_ms < rest_until_ms_ || (!heating_active_ && missing_k <= 0.0)) {
        return 0.0;
    }
    const double highest_w = std::max(lowest_power_w_, kHighestPowerW * max_modulation_);
    return std::clamp(kHighestPowerW * missing_k / kFullPowerBelowK, lowest_power_w_, highest_w);
}

double Boiler::wanted_power_w(std::int64_t now_ms, const Knobs& knobs) {
    if (knobs.is_on(Knob::BoilerFault)) {
        return 0.0;
    }
    making_hot_water_ = hot_water_requested_ && now_ms < tap_until_ms_;
    if (making_hot_water_) {
        heating_active_ = false;
        return kHighestPowerW;
    }
    const double heating_w = wants_heating(now_ms, knobs) ? heating_power_w(now_ms) : 0.0;
    heating_active_ = heating_w > 0.0;
    return heating_w;
}

void Boiler::advance(std::int64_t now_ms, double seconds, double room_c, const Knobs& knobs) {
    const bool was_burning = flame();
    power_w_ = wanted_power_w(now_ms, knobs);
    if (flame() && !was_burning) {
        ++burner_starts_;
    }
    if (flame()) {
        burner_s_ += seconds;
        gas_j_ += power_w_ * seconds;
    }
    const double extra_k = making_hot_water_ ? hot_water_setpoint_c_ + kExchangerK - radiator_flow_c() : 0.0;
    hot_water_extra_k_ += (extra_k - hot_water_extra_k_) * std::min(1.0, seconds / kPipeS);
    const double into_water_w = making_hot_water_ ? 0.0 : power_w_;
    water_c_ += (into_water_w - radiator_w(room_c)) * seconds / kWaterJPerK;
}

}  // namespace ot3::sim
