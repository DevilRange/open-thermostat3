#include "ot3/display/dimming.h"

#include <algorithm>
#include <limits>

#include "ot3/elapsed.h"

namespace ot3::display {

namespace {
constexpr std::uint32_t kMsPerSecond = 1000;
}  // namespace

Light Dimming::update(std::uint32_t now_ms, const LightSettings& settings) {
    const std::uint32_t passed_ms = elapsed_ms(now_ms, last_ms_);
    idle_ms_ += std::min(passed_ms, std::numeric_limits<std::uint32_t>::max() - idle_ms_);
    last_ms_ = now_ms;
    if (off_on_demand_ || (settings.off_after_s != 0 && idle_ms_ >= settings.off_after_s * kMsPerSecond)) {
        return Light::Off;
    }
    if (settings.dim_after_s != 0 && idle_ms_ >= settings.dim_after_s * kMsPerSecond) {
        return Light::Dimmed;
    }
    return Light::Bright;
}

void Dimming::touched(std::uint32_t now_ms) {
    last_ms_ = now_ms;
    idle_ms_ = 0;
    off_on_demand_ = false;
}

void Dimming::ask_for(Light light, const LightSettings& settings) {
    if (light == Light::Off) {
        off_on_demand_ = true;
    } else if (light == Light::Dimmed && settings.dim_after_s != 0) {
        off_on_demand_ = false;
        idle_ms_ = settings.dim_after_s * kMsPerSecond;
    }
}

}  // namespace ot3::display
