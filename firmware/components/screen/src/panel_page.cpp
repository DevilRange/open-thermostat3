#include "panel_page.h"

#include "assets.h"
#include "palette.h"

namespace ot3::screen {
namespace {

constexpr lv_coord_t kFullSize = LV_PCT(100);
constexpr Padding kPagePadding{.top = 8, .right = 8, .bottom = 8, .left = 8};
constexpr lv_coord_t kTitleHeight = 48;

}  // namespace

lv_obj_t* add_panel_page(lv_obj_t* content) {
    lv_obj_t* page = add_container(content, kFullSize, kFullSize);
    lv_obj_center(page);
    set_padding(page, kPagePadding);
    set_gap(page, 0, 0);
    return page;
}

lv_obj_t* add_panel(lv_obj_t* page, const char* title, const Padding& padding, const FlexPlacement& placement) {
    lv_obj_t* panel = lv_obj_create(page);
    lv_obj_set_size(panel, kFullSize, kFullSize);
    lv_obj_center(panel);
    lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(panel, lv_color_hex(palette::kBackground), LV_PART_MAIN);
    lv_obj_set_style_border_color(panel, lv_color_hex(palette::kTileBorder), LV_PART_MAIN);
    set_padding(panel, padding);
    set_row(panel, placement);
    lv_obj_set_flex_flow(panel, LV_FLEX_FLOW_ROW_WRAP);

    lv_obj_t* box = add_box(panel, kFullSize, kTitleHeight);
    set_row(box, {.main = LV_FLEX_ALIGN_CENTER, .cross = LV_FLEX_ALIGN_CENTER, .lines = LV_FLEX_ALIGN_CENTER});
    lv_label_set_text_static(add_label(box, fonts::kTitle, palette::kPanelText), title);
    return panel;
}

lv_obj_t* add_box(lv_obj_t* parent, lv_coord_t width, lv_coord_t height) {
    lv_obj_t* box = lv_obj_create(parent);
    lv_obj_remove_style_all(box);
    lv_obj_set_size(box, width, height);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    return box;
}

}  // namespace ot3::screen
