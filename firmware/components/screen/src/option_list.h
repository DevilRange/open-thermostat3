#pragma once
#include <lvgl.h>

#include <span>
#include <string_view>

#include "ot3/screen/line_text.h"
#include "widgets.h"

// Drop-down lists of what was found nearby.
namespace ot3::screen {

// A row for the list and the arrow beside it.
[[nodiscard]] lv_obj_t* add_list_row(lv_obj_t* panel, const Padding& padding);
[[nodiscard]] lv_obj_t* add_option_list(lv_obj_t* row);

// The lines of a list change only while it is closed: it opens upwards, so a new line would move the others under the
// finger, and LVGL would go on showing the old text, which it has freed. The callers ask lv_dropdown_is_open() first.

// An option that cannot be a line of its own is left out everywhere: an empty one, one with a line break, one longer
// than a LineText.

// Adds a line at the end unless the list has it already. Nothing is removed or moved, so a choice stays.
// The first line takes the place of the empty one that a list has at the start.
void add_option(lv_obj_t* dropdown, std::string_view option);
// Leaves one empty line. As in the original the number of the chosen line stays.
void clear_options(lv_obj_t* dropdown);
// The lines are `first` and then `options`.
[[nodiscard]] bool has_options(const lv_obj_t* dropdown, std::string_view first,
                               std::span<const std::string_view> options);
// Replaces all lines and chooses the first one.
void set_options(lv_obj_t* dropdown, std::string_view first, std::span<const std::string_view> options);
// Without effect if there is no such line.
void choose_option(lv_obj_t* dropdown, std::string_view option);
[[nodiscard]] LineText chosen_option(const lv_obj_t* dropdown);

}  // namespace ot3::screen
