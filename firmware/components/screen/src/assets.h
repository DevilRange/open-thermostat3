#pragma once
#include <lvgl.h>

#include "ot3_font4.h"
#include "screen_assets.h"

// Every font of the screen by its use. The icons are named in screen_assets.h, which exists in a free and in a private
// variant.
namespace ot3::screen::fonts {

inline constexpr const lv_font_t& kDefault = lv_font_montserrat_14;
inline constexpr const lv_font_t& kStatus = lv_font_montserrat_20;
inline constexpr const lv_font_t& kPauseReason = lv_font_montserrat_14;
inline constexpr const lv_font_t& kTarget = lv_font_montserrat_32;
inline constexpr const lv_font_t& kTileTemperature = lv_font_montserrat_32;
inline constexpr const lv_font_t& kTileTarget = lv_font_montserrat_26;
inline constexpr const lv_font_t& kTitle = lv_font_montserrat_20;
inline constexpr const lv_font_t& kSettingNumber = lv_font_montserrat_20;
inline constexpr const lv_font_t& kMessage = ot3_font4;
inline constexpr const lv_font_t& kScheduleRow = lv_font_montserrat_20;
inline constexpr const lv_font_t& kTimeRoller = lv_font_montserrat_20;
inline constexpr const lv_font_t& kFormTemperature = lv_font_montserrat_38;
inline constexpr const lv_font_t& kStepSign = lv_font_montserrat_36;
inline constexpr const lv_font_t& kLargeDigits = ot3_digits_large;

}  // namespace ot3::screen::fonts
