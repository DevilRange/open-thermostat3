#include "widgets.h"

#include <string_view>

#include "palette.h"

namespace ot3::screen {
namespace {

constexpr lv_coord_t kFullSize = LV_PCT(100);
constexpr Padding kDialPagePadding{.top = 8, .right = 8, .bottom = 16, .left = 8};
constexpr lv_coord_t kModeButtonSize = 48;
constexpr lv_coord_t kModeButtonRadius = 40;
constexpr lv_coord_t kSwitchWidth = 50;
constexpr lv_coord_t kSwitchHeight = 25;

}  // namespace

lv_obj_t* add_container(lv_obj_t* parent, lv_coord_t width, lv_coord_t height) {
    lv_obj_t* container = lv_obj_create(parent);
    lv_obj_set_size(container, width, height);
    lv_obj_clear_flag(container, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(container, 0, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(container, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_width(container, 0, LV_PART_MAIN);
    set_padding(container, kNoPadding);
    return container;
}

void set_padding(lv_obj_t* obj, const Padding& padding) {
    lv_obj_set_style_pad_top(obj, padding.top, LV_PART_MAIN);
    lv_obj_set_style_pad_right(obj, padding.right, LV_PART_MAIN);
    lv_obj_set_style_pad_bottom(obj, padding.bottom, LV_PART_MAIN);
    lv_obj_set_style_pad_left(obj, padding.left, LV_PART_MAIN);
}

void set_row(lv_obj_t* container, const FlexPlacement& placement) {
    lv_obj_set_flex_flow(container, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(container, placement.main, placement.cross, placement.lines);
}

void set_gap(lv_obj_t* container, lv_coord_t between_rows, lv_coord_t between_columns) {
    lv_obj_set_style_pad_row(container, between_rows, LV_PART_MAIN);
    lv_obj_set_style_pad_column(container, between_columns, LV_PART_MAIN);
}

lv_obj_t* add_label(lv_obj_t* parent, const lv_font_t& font, std::uint32_t color) {
    lv_obj_t* label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, &font, LV_PART_MAIN);
    lv_obj_set_style_text_color(label, lv_color_hex(color), LV_PART_MAIN);
    return label;
}

lv_obj_t* add_image_button(lv_obj_t* parent, const lv_img_dsc_t& icon, lv_coord_t size) {
    lv_obj_t* button = lv_imgbtn_create(parent);
    lv_imgbtn_set_src(button, LV_IMGBTN_STATE_RELEASED, nullptr, &icon, nullptr);
    lv_obj_set_size(button, size, size);
    lv_obj_set_style_img_recolor(button, lv_color_hex(palette::kButtonIcon), LV_PART_MAIN);
    lv_obj_set_style_img_recolor_opa(button, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(button, lv_color_hex(palette::kPressed), kPressedMain);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, kPressedMain);
    return button;
}

lv_obj_t* add_switch(lv_obj_t* parent) {
    lv_obj_t* on_off = lv_switch_create(parent);
    lv_obj_set_size(on_off, kSwitchWidth, kSwitchHeight);
    return on_off;
}

void style_plain_icon(lv_obj_t* icon, std::uint32_t background) {
    lv_obj_set_style_bg_color(icon, lv_color_hex(background), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(icon, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_img_recolor(icon, lv_color_hex(palette::kButtonIcon), LV_PART_MAIN);
    lv_obj_set_style_img_recolor_opa(icon, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_img_recolor_opa(icon, LV_OPA_TRANSP, kPressedMain);
}

lv_obj_t* add_mode_button(lv_obj_t* row, const lv_img_dsc_t& icon) {
    lv_obj_t* button = add_image_button(row, icon, kModeButtonSize);
    lv_obj_set_style_img_recolor_opa(button, LV_OPA_TRANSP, kCheckedMain);
    lv_obj_set_style_img_recolor_opa(button, LV_OPA_TRANSP, kPressedMain);
    lv_obj_set_style_radius(button, kModeButtonRadius, kPressedMain);
    return button;
}

lv_obj_t* add_dial_page(lv_obj_t* content, lv_coord_t y) {
    lv_obj_t* page = add_container(content, kFullSize, kFullSize);
    lv_obj_align(page, LV_ALIGN_CENTER, 0, y);
    set_padding(page, kDialPagePadding);
    return page;
}

bool set_text(lv_obj_t* label, const LineText& text) {
    if (std::string_view(lv_label_get_text(label)) == text.view()) {
        return false;
    }
    lv_label_set_text(label, text.c_str());
    return true;
}

void limit_width(lv_obj_t* label, lv_coord_t width) {
    lv_point_t size;
    lv_txt_get_size(&size, lv_label_get_text(label), lv_obj_get_style_text_font(label, LV_PART_MAIN),
                    lv_obj_get_style_text_letter_space(label, LV_PART_MAIN),
                    lv_obj_get_style_text_line_space(label, LV_PART_MAIN), LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const bool is_too_long = size.x > width;
    lv_label_set_long_mode(label, is_too_long ? LV_LABEL_LONG_SCROLL_CIRCULAR : LV_LABEL_LONG_WRAP);
    lv_obj_set_width(label, is_too_long ? width : LV_SIZE_CONTENT);
}

void set_text_color(lv_obj_t* label, std::uint32_t color) {
    const lv_color_t wanted = lv_color_hex(color);
    if (lv_obj_get_style_text_color(label, LV_PART_MAIN).full != wanted.full) {
        lv_obj_set_style_text_color(label, wanted, LV_PART_MAIN);
    }
}

void set_image(lv_obj_t* image, const lv_img_dsc_t& picture) {
    if (lv_img_get_src(image) != &picture) {
        lv_img_set_src(image, &picture);
    }
}

void set_recolor_opacity(lv_obj_t* image, lv_opa_t opacity) {
    if (lv_obj_get_style_img_recolor_opa(image, LV_PART_MAIN) != opacity) {
        lv_obj_set_style_img_recolor_opa(image, opacity, LV_PART_MAIN);
    }
}

void set_arc_color(lv_obj_t* arc, lv_part_t part, std::uint32_t color) {
    const lv_color_t wanted = lv_color_hex(color);
    if (lv_obj_get_style_arc_color(arc, part).full != wanted.full) {
        lv_obj_set_style_arc_color(arc, wanted, part);
    }
}

void set_visible(lv_obj_t* obj, bool visible) {
    if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN) == visible) {
        if (visible) {
            lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

void set_clickable(lv_obj_t* obj, bool clickable) {
    if (clickable) {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    } else {
        lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    }
}

void set_checked(lv_obj_t* obj, bool checked) {
    if (checked) {
        lv_obj_add_state(obj, LV_STATE_CHECKED);
    } else {
        lv_obj_clear_state(obj, LV_STATE_CHECKED);
    }
}

}  // namespace ot3::screen
