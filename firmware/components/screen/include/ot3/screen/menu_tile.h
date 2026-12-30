#pragma once
#include <lvgl.h>

#include <cstdint>

#include "ot3/screen/line_text.h"
#include "ot3/screen/page.h"
#include "ot3/screen/pinned.h"
#include "ot3/screen/target_scale.h"

namespace ot3::screen {

// One of the four fields of a menu page. A tap anywhere on it opens its page.
class MenuTile : private Pinned {
public:
    MenuTile(lv_obj_t* menu_page, PageName target, Navigator& navigator);
    [[nodiscard]] lv_obj_t* element() const { return element_; }

private:
    void tapped();

    Navigator& navigator_;
    PageName target_;
    lv_obj_t* element_;
};

// The text at the bottom of a tile. It must live as long as the tile.
void add_caption(const MenuTile& tile, const char* text);

// A tile with a picture.
class IconTile {
public:
    IconTile(lv_obj_t* menu_page, PageName target, Navigator& navigator, const char* caption, const lv_img_dsc_t& icon);
    void show_icon(const lv_img_dsc_t& icon);

private:
    MenuTile tile_;
    lv_obj_t* icon_;
};

// A tile with a small ring, temperature and target. It only shows; touches go to the tile.
class DialTile {
public:
    DialTile(lv_obj_t* menu_page, PageName target, Navigator& navigator, const char* caption,
             std::uint32_t target_color);

    void show_target(const TargetScale& scale, float target_c);
    void show_ring_color(std::uint32_t color);
    void show_texts(const LineText& temperature, const LineText& target);

private:
    MenuTile tile_;
    lv_obj_t* ring_;
    lv_obj_t* temperature_;
    lv_obj_t* target_;
};

}  // namespace ot3::screen
