#include "ot3/screen/screen.h"

#include <initializer_list>

#include "assets.h"
#include "message.h"
#include "palette.h"
#include "widgets.h"

namespace ot3::screen {
namespace {

constexpr lv_coord_t kFullSize = LV_PCT(100);
constexpr lv_coord_t kMenuButtonSize = 48;
constexpr lv_coord_t kMenuButtonX = 196;
constexpr lv_coord_t kMenuButtonY = -180;
constexpr lv_coord_t kArrowSize = 56;
constexpr lv_coord_t kArrowRadius = 16;
constexpr lv_coord_t kArrowX = 206;

[[nodiscard]] lv_obj_t* add_root() {
    lv_obj_t* root = lv_obj_create(nullptr);
    lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(root, lv_color_hex(palette::kBackground), LV_PART_MAIN);
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(root, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER);
    set_gap(root, 0, 0);
    return root;
}

[[nodiscard]] lv_obj_t* add_content(lv_obj_t* root) {
    lv_obj_t* content = add_container(root, kFullSize, 0);
    lv_obj_set_flex_grow(content, 1);
    return content;
}

// A button that lies above the pages.
[[nodiscard]] lv_obj_t* add_button(lv_obj_t* content, const lv_img_dsc_t& icon, lv_coord_t size, lv_point_t place) {
    lv_obj_t* button = add_image_button(content, icon, size);
    lv_obj_align(button, LV_ALIGN_CENTER, place.x, place.y);
    lv_obj_set_style_bg_color(button, lv_color_hex(palette::kBackground), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(button, LV_OPA_COVER, LV_PART_MAIN);
    return button;
}

[[nodiscard]] lv_obj_t* add_arrow(lv_obj_t* content, const lv_img_dsc_t& icon, lv_coord_t x) {
    lv_obj_t* arrow = add_button(content, icon, kArrowSize, {.x = x, .y = 0});
    lv_obj_set_style_radius(arrow, kArrowRadius, LV_PART_MAIN);
    lv_obj_set_style_border_color(arrow, lv_color_hex(palette::kTileBorder), LV_PART_MAIN);
    lv_obj_set_style_border_width(arrow, 1, LV_PART_MAIN);
    lv_obj_set_style_img_recolor_opa(arrow, LV_OPA_TRANSP, kPressedMain);
    return arrow;
}

[[nodiscard]] bool is_menu(PageName page) {
    return page == PageName::MenuClimate || page == PageName::MenuDevice;
}

}  // namespace

Screen::Screen(Actions& actions, const Corrections& corrections)
    : root_(add_root()),
      bar_(root_.get()),
      content_(add_content(root_.get())),
      heating_(content_, actions, corrections),
      water_(content_, actions, corrections),
      sensor_(content_, actions, corrections),
      schedule_(content_, actions, corrections),
      wifi_(content_, actions, *this, corrections),
      display_(content_, actions),
      info_(content_, actions, corrections),
      reset_(content_, actions, *this, corrections),
      climate_menu_(content_, *this, corrections),
      device_menu_(content_, *this),
      menu_button_(add_button(content_, ot3_icon_menu, kMenuButtonSize, {.x = kMenuButtonX, .y = kMenuButtonY})),
      previous_(add_arrow(content_, ot3_arrow_left, -kArrowX)),
      next_(add_arrow(content_, ot3_arrow_right, kArrowX)) {
    for (const Page* page : std::initializer_list<const Page*>{
             &water_,
             &sensor_,
             &schedule_,
             &wifi_,
             &display_,
             &info_,
             &reset_,
             &climate_menu_,
             &device_menu_,
         }) {
        set_visible(page->container(), false);
    }
    set_visible(previous_, false);
    set_visible(next_, false);
    on_event<&Screen::leave_page>(menu_button_, LV_EVENT_CLICKED, this);
    on_event<&Screen::open_menu>(previous_, LV_EVENT_CLICKED, this);
    on_event<&Screen::open_second_menu>(next_, LV_EVENT_CLICKED, this);
}

Page& Screen::find(PageName page) {
    switch (page) {
        case PageName::Water:
            return water_;
        case PageName::Sensor:
            return sensor_;
        case PageName::Schedule:
            return schedule_;
        case PageName::Wifi:
            return wifi_;
        case PageName::Display:
            return display_;
        case PageName::Info:
            return info_;
        case PageName::Reset:
            return reset_;
        case PageName::MenuClimate:
            return climate_menu_;
        case PageName::MenuDevice:
            return device_menu_;
        case PageName::Heating:
            break;
    }
    return heating_;
}

void Screen::open(PageName page) {
    Page& next = find(page);
    set_visible(find(shown_).container(), false);
    set_visible(next.container(), true);
    set_visible(menu_button_, !is_menu(page));
    set_visible(next_, page == PageName::MenuClimate);
    set_visible(previous_, page == PageName::MenuDevice);
    shown_ = page;
    next.opened();
}

void Screen::leave_page() {
    find(shown_).left();
    open_menu();
}

void Screen::show_message(std::string_view text) const {
    draw_message(root(), text);
}

void Screen::refresh(const View& view) {
    bar_.refresh(view);
    if (is_menu(shown_)) {
        climate_menu_.refresh(view);
        device_menu_.refresh(view);
    } else {
        find(shown_).refresh(view);
        set_visible(menu_button_, !find(shown_).hides_menu_button());
    }
}

}  // namespace ot3::screen
