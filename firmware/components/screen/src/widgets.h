#pragma once
#include <lvgl.h>

#include <cstdint>

#include "ot3/screen/line_text.h"

// Small helpers around LVGL that every page uses: the common styles in one place, and changes that cost nothing if
// nothing changes (LVGL redraws an element at every call, even with the same value).
namespace ot3::screen {

struct Padding {
    lv_coord_t top;
    lv_coord_t right;
    lv_coord_t bottom;
    lv_coord_t left;
};
inline constexpr Padding kNoPadding{.top = 0, .right = 0, .bottom = 0, .left = 0};

struct FlexPlacement {
    lv_flex_align_t main;
    lv_flex_align_t cross;
    lv_flex_align_t lines;
};

[[nodiscard]] constexpr lv_style_selector_t selector(lv_part_t part, lv_state_t state) {
    return part | state;
}
inline constexpr lv_style_selector_t kPressedMain = selector(LV_PART_MAIN, LV_STATE_PRESSED);
inline constexpr lv_style_selector_t kCheckedMain = selector(LV_PART_MAIN, LV_STATE_CHECKED);

// An invisible container that does not scroll.
[[nodiscard]] lv_obj_t* add_container(lv_obj_t* parent, lv_coord_t width, lv_coord_t height);
void set_padding(lv_obj_t* obj, const Padding& padding);
void set_row(lv_obj_t* container, const FlexPlacement& placement);
void set_gap(lv_obj_t* container, lv_coord_t between_rows, lv_coord_t between_columns);

[[nodiscard]] lv_obj_t* add_label(lv_obj_t* parent, const lv_font_t& font, std::uint32_t color);
[[nodiscard]] lv_obj_t* add_image_button(lv_obj_t* parent, const lv_img_dsc_t& icon, lv_coord_t size);
[[nodiscard]] lv_obj_t* add_switch(lv_obj_t* parent);
// A grey icon on this background, in its own colour while pressed.
void style_plain_icon(lv_obj_t* icon, std::uint32_t background);
// For the row of a Dial: lit while checked, round background while pressed.
[[nodiscard]] lv_obj_t* add_mode_button(lv_obj_t* row, const lv_img_dsc_t& icon);
// Full size, for a Dial. `y`: offset from the centre of the content area.
[[nodiscard]] lv_obj_t* add_dial_page(lv_obj_t* content, lv_coord_t y);

// True if this is another text than before.
bool set_text(lv_obj_t* label, const LineText& text);
// A text that is wider than this moves through the label without end; for any other the label stays as wide as the
// text.
void limit_width(lv_obj_t* label, lv_coord_t width);
void set_text_color(lv_obj_t* label, std::uint32_t color);
void set_image(lv_obj_t* image, const lv_img_dsc_t& picture);
// How much of its second colour is mixed into an icon.
void set_recolor_opacity(lv_obj_t* image, lv_opa_t opacity);
void set_arc_color(lv_obj_t* arc, lv_part_t part, std::uint32_t color);
void set_visible(lv_obj_t* obj, bool visible);
void set_clickable(lv_obj_t* obj, bool clickable);
void set_checked(lv_obj_t* obj, bool checked);

// Calls a member function of `owner` at an event. The owner must live at least as long as the element.
template <auto Method, typename Owner>
void on_event(lv_obj_t* obj, lv_event_code_t code, Owner* owner) {
    lv_obj_add_event_cb(
        obj, [](lv_event_t* event) { (static_cast<Owner*>(lv_event_get_user_data(event))->*Method)(); }, code, owner);
}

}  // namespace ot3::screen
