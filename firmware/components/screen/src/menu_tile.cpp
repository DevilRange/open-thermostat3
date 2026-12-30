#include "ot3/screen/menu_tile.h"

#include "assets.h"
#include "palette.h"
#include "texts.h"
#include "widgets.h"

namespace ot3::screen {
namespace {

constexpr lv_coord_t kTileSize = 212;
constexpr lv_coord_t kTileRadius = 8;
constexpr lv_coord_t kCaptionY = 86;
constexpr lv_coord_t kRingSize = 180;
constexpr lv_coord_t kTemperatureY = -17;
constexpr lv_coord_t kTargetY = 26;

[[nodiscard]] lv_obj_t* add_tile(lv_obj_t* menu_page) {
    lv_obj_t* tile = lv_obj_create(menu_page);
    lv_obj_set_size(tile, kTileSize, kTileSize);
    lv_obj_clear_flag(tile, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(tile, kTileRadius, LV_PART_MAIN);
    lv_obj_set_style_bg_color(tile, lv_color_hex(palette::kTile), LV_PART_MAIN);
    lv_obj_set_style_border_color(tile, lv_color_hex(palette::kTileBorder), LV_PART_MAIN);
    lv_obj_set_style_border_width(tile, 1, LV_PART_MAIN);
    return tile;
}

[[nodiscard]] lv_obj_t* add_ring(lv_obj_t* tile) {
    lv_obj_t* ring = lv_arc_create(tile);
    lv_obj_set_size(ring, kRingSize, kRingSize);
    lv_obj_center(ring);
    lv_obj_clear_flag(ring, LV_OBJ_FLAG_CLICKABLE);
    lv_arc_set_value(ring, 0);  // LVGL draws a ring without a value half full
    lv_obj_set_style_arc_color(ring, lv_color_hex(palette::kPressed), LV_PART_MAIN);
    lv_obj_set_style_bg_color(ring, lv_color_hex(palette::kKnob), LV_PART_KNOB);
    return ring;
}

[[nodiscard]] lv_obj_t* add_number(lv_obj_t* ring, const lv_font_t& font, std::uint32_t color, lv_coord_t y) {
    lv_obj_t* label = add_label(ring, font, color);
    lv_label_set_text_static(label, texts::kNumberAtStart);
    lv_obj_align(label, LV_ALIGN_CENTER, 0, y);
    return label;
}

// In the order of the original: the caption, then the icon.
[[nodiscard]] lv_obj_t* add_captioned_icon(const MenuTile& tile, const char* caption, const lv_img_dsc_t& icon) {
    add_caption(tile, caption);
    lv_obj_t* image = lv_img_create(tile.element());
    lv_img_set_src(image, &icon);
    lv_obj_center(image);
    lv_obj_clear_flag(image, LV_OBJ_FLAG_SCROLLABLE);
    return image;
}

}  // namespace

MenuTile::MenuTile(lv_obj_t* menu_page, PageName target, Navigator& navigator)
    : navigator_(navigator), target_(target), element_(add_tile(menu_page)) {
    on_event<&MenuTile::tapped>(element_, LV_EVENT_CLICKED, this);
}

void MenuTile::tapped() {
    navigator_.open(target_);
}

void add_caption(const MenuTile& tile, const char* text) {
    lv_obj_t* label = add_label(tile.element(), fonts::kDefault, palette::kTileText);
    lv_label_set_text_static(label, text);
    lv_obj_align(label, LV_ALIGN_CENTER, 0, kCaptionY);
}

IconTile::IconTile(lv_obj_t* menu_page, PageName target, Navigator& navigator, const char* caption,
                   const lv_img_dsc_t& icon)
    : tile_(menu_page, target, navigator), icon_(add_captioned_icon(tile_, caption, icon)) {}

void IconTile::show_icon(const lv_img_dsc_t& icon) {
    set_image(icon_, icon);
}

DialTile::DialTile(lv_obj_t* menu_page, PageName target, Navigator& navigator, const char* caption,
                   std::uint32_t target_color)
    : tile_(menu_page, target, navigator),
      ring_(add_ring(tile_.element())),
      temperature_(add_number(ring_, fonts::kTileTemperature, palette::kTileTemperature, kTemperatureY)),
      target_(add_number(ring_, fonts::kTileTarget, target_color, kTargetY)) {
    add_caption(tile_, caption);
}

void DialTile::show_target(const TargetScale& scale, float target_c) {
    lv_arc_set_range(ring_, to_ring(scale, scale.min_c), to_ring(scale, scale.max_c));
    lv_arc_set_value(ring_, to_ring(scale, limited(scale, target_c)));
}

void DialTile::show_ring_color(std::uint32_t color) {
    set_arc_color(ring_, LV_PART_INDICATOR, color);
}

void DialTile::show_texts(const LineText& temperature, const LineText& target) {
    set_text(temperature_, temperature);
    set_text(target_, target);
}

}  // namespace ot3::screen
