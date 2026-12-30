#pragma once

#include <cstdint>

namespace ot3::display {

/// The four settings of the page "Display" (specs/05c-display.md, section 5).
struct LightSettings {
    std::uint8_t active_brightness = 0;
    std::uint8_t dimmed_brightness = 0;
    std::uint8_t dim_after_s = 0;  ///< 0: never
    std::uint8_t off_after_s = 0;  ///< 0: never
    bool previews_dimmed = false;  ///< the user is setting the dimmed brightness and wants to see it
};

enum class Light : std::uint8_t { Bright, Dimmed, Off };

/// How bright the display is, by the time since the last touch.
class Dimming {
public:
    /// In every pass of the main loop.
    [[nodiscard]] Light update(std::uint32_t now_ms, const LightSettings& settings);
    void touched(std::uint32_t now_ms);
    /// On demand from Home Assistant: as if just now the time for it had passed. So "Dimmed" also wakes a dark display,
    /// and does nothing if the display is never to dim; "Off" works in any case (B59).
    void ask_for(Light light, const LightSettings& settings);

private:
    std::uint32_t last_ms_ = 0;
    std::uint32_t idle_ms_ = 0;  // stays at its highest value, so nothing happens when the clock starts again at 0
    bool off_on_demand_ = false;
};

}  // namespace ot3::display
