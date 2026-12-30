#include "ot3/hybrid_inputs.h"

namespace ot3::hybrid {
namespace {

float between(float value, float low, float high) {
    return low < value && value < high ? value : kNoValue;
}

}  // namespace

BoilerSample boiler_sample(const BoilerReadings& readings) {
    constexpr float kLowestFlow = 0.5F;
    constexpr float kHighestFlow = 110.0F;
    constexpr float kLowestReturn = 5.0F;
    constexpr float kHighestReturn = 95.0F;
    constexpr std::uint8_t kFullModulation = 100;

    BoilerSample sample;
    sample.flow_c = between(readings.flow_c, kLowestFlow, kHighestFlow);
    if (readings.return_usable) {
        sample.return_c = between(readings.return_c, kLowestReturn, kHighestReturn);
    }
    if (readings.modulation_percent <= kFullModulation) {
        sample.modulation_percent = static_cast<float>(readings.modulation_percent);
    }
    if (readings.capacity_kw != 0) {
        sample.min_modulation_percent = static_cast<float>(readings.min_modulation_percent);
    }
    sample.flame = readings.flame;
    sample.ch_active = readings.ch_active;
    sample.hot_water_active = readings.hot_water_active;
    sample.on_off_control_allowed = !readings.pump_control_off;
    return sample;
}

}  // namespace ot3::hybrid
