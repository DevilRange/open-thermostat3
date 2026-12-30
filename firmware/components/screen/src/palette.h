#pragma once
#include <cstdint>

// Every colour that the pages set, as the panel shows it (0xRRGGBB, exact in RGB565). The rest comes from LVGL's dark
// theme. Values: specs/05d-screen-design.md, sections 4 to 16.
namespace ot3::screen::palette {

inline constexpr std::uint32_t kBackground = 0x000000;
inline constexpr std::uint32_t kPressed =
    0x292829;  // behind a pressed button, track of a ring, colour mixed into unlit icons
inline constexpr std::uint32_t kButtonIcon = 0x6a6d6a;  // icon of a button that is not chosen
inline constexpr std::uint32_t kBarText = 0x6a6d6a;
inline constexpr std::uint32_t kStepButton = 0x9c999c;  // border and sign of "-" and "+"
inline constexpr std::uint32_t kStepButtonPressed = 0xffffff;
inline constexpr std::uint32_t kKnob = 0xffffff;
inline constexpr std::uint32_t kStatus = 0x838183;
inline constexpr std::uint32_t kPauseReason = 0x6a6d6a;  // F05
inline constexpr std::uint32_t kError = 0xde3441;
inline constexpr std::uint32_t kHeat = 0xff8100;
inline constexpr std::uint32_t kHeatTarget = 0xff6d20;
inline constexpr std::uint32_t kCool = 0x08a1ee;
inline constexpr std::uint32_t kWater = 0x2095f6;
inline constexpr std::uint32_t kWaterRing = 0x08a1ee;
inline constexpr std::uint32_t kManual = 0x00898b;
inline constexpr std::uint32_t kOff = kPressed;  // invisible on the track
inline constexpr std::uint32_t kTile = 0x181c18;
inline constexpr std::uint32_t kTileBorder = 0x313431;  // also of the arrows between the menu pages
inline constexpr std::uint32_t kTileText = 0x6a6d6a;
inline constexpr std::uint32_t kTileTemperature = 0xffffff;
inline constexpr std::uint32_t kPanelText = 0x6a6d6a;  // title and captions of a setting page
inline constexpr std::uint32_t kChosen = 0xffffff;     // caption of the chosen sensor
inline constexpr std::uint32_t kNotChosen = 0x292829;  // caption of the others, colour mixed into their icons
inline constexpr std::uint32_t kMessage = 0xffffff;
inline constexpr std::uint32_t kDeleteButton = 0x292831;
inline constexpr std::uint32_t kTickBox = 0x292831;
inline constexpr std::uint32_t kSliderTrack = 0x181c18;
inline constexpr std::uint32_t kActiveBrightness = 0xff6d20;

}  // namespace ot3::screen::palette
