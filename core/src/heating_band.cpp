#include "ot3/heating_band.h"

#include <cmath>
#include <limits>

namespace ot3::control {

float HeatingBand::flow_setpoint(float target_c, float room_c, float outside_c, const BandSettings& band) {
    constexpr float kNoHeating = std::numeric_limits<float>::quiet_NaN();
    if (std::isnan(outside_c)) {
        return kNoHeating;
    }
    // The order of these comparisons decides what an unknown temperature does: here it heats.
    heating_ = heating_ ? !(target_c + band.top_k < room_c) : !(target_c + band.bottom_k <= room_c);
    if (deviations_.band_off_without_number && (std::isnan(target_c) || std::isnan(room_c))) {
        heating_ = false;
    }
    return heating_ ? std::fma(band.curve_slope, outside_c, band.curve_offset_c) : kNoHeating;
}

}  // namespace ot3::control
