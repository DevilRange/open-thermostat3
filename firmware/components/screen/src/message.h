#pragma once
#include <lvgl.h>

#include <string_view>

// The message before a restart (specs/05d-screen-design.md, section 16).
namespace ot3::screen {

// Covers everything below `root` for good and draws it before it returns.
void draw_message(lv_obj_t* root, std::string_view text);

}  // namespace ot3::screen
