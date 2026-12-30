#pragma once
#include <lvgl.h>

#include "widgets.h"

// The frame that the setting pages share: a black panel with a thin border, a title, and boxes that only place things.
namespace ot3::screen {

[[nodiscard]] lv_obj_t* add_panel_page(lv_obj_t* content);
// Fills the page. Its children stand in rows, which wrap; the first row is the title.
[[nodiscard]] lv_obj_t* add_panel(lv_obj_t* page, const char* title, const Padding& padding,
                                  const FlexPlacement& placement);
// Without any style of the theme; takes no touch.
[[nodiscard]] lv_obj_t* add_box(lv_obj_t* parent, lv_coord_t width, lv_coord_t height);

}  // namespace ot3::screen
