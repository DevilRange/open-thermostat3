#include "ot3/screen/bar.h"

#include "assets.h"
#include "ot3/screen/line_text.h"
#include "palette.h"
#include "texts.h"
#include "widgets.h"

namespace ot3::screen {
namespace {

constexpr lv_coord_t kFullWidth = LV_PCT(100);
constexpr lv_coord_t kBarHeight = 32;
constexpr lv_coord_t kIconsWidth = 80;
constexpr lv_coord_t kIconGap = 8;
constexpr Padding kPadding{.top = 8, .right = 8, .bottom = 8, .left = 8};
// Of the grey that is mixed into the white icon.
constexpr lv_opa_t kLitOpacity = 0;
constexpr lv_opa_t kUnlitOpacity = 200;

[[nodiscard]] lv_obj_t* add_icon(lv_obj_t* parent, const lv_img_dsc_t& icon) {
    lv_obj_t* image = lv_img_create(parent);
    lv_img_set_src(image, &icon);
    lv_obj_clear_flag(image, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_img_recolor(image, lv_color_hex(palette::kPressed), LV_PART_MAIN);
    lv_obj_set_style_img_recolor_opa(image, kLitOpacity, LV_PART_MAIN);
    return image;
}

void set_lit(lv_obj_t* icon, bool lit) {
    set_recolor_opacity(icon, lit ? kLitOpacity : kUnlitOpacity);
}

[[nodiscard]] LineText address_text(const NetworkView& network) {
    LineText text;
    if (!network.station_address.empty()) {
        text.append(network.station_address);
    } else if (!network.setup_address.empty()) {
        text.append(network.setup_address).append(texts::kSetupNetwork);
    } else {
        text.append(texts::kConnecting);
    }
    return text;
}

}  // namespace

Bar::Bar(lv_obj_t* root) {
    lv_obj_t* bar = add_container(root, kFullWidth, kBarHeight);
    set_row(bar, {.main = LV_FLEX_ALIGN_END, .cross = LV_FLEX_ALIGN_START, .lines = LV_FLEX_ALIGN_START});
    set_gap(bar, 0, 0);
    add_address(bar);
    add_icons(bar);
}

void Bar::add_address(lv_obj_t* bar) {
    lv_obj_t* box = add_container(bar, 0, kBarHeight);
    lv_obj_set_flex_grow(box, 1);
    set_padding(box, kPadding);
    address_ = add_label(box, fonts::kDefault, palette::kBarText);
    lv_obj_align(address_, LV_ALIGN_LEFT_MID, 0, 0);
}

void Bar::add_icons(lv_obj_t* bar) {
    lv_obj_t* icons = add_container(bar, kIconsWidth, kBarHeight);
    set_padding(icons, kPadding);
    set_row(icons, {.main = LV_FLEX_ALIGN_END, .cross = LV_FLEX_ALIGN_START, .lines = LV_FLEX_ALIGN_START});
    set_gap(icons, 0, kIconGap);
    wifi_ = add_icon(icons, ot3_bar_wifi);
    bluetooth_ = add_icon(icons, ot3_bar_bluetooth);
    opentherm_ = add_icon(icons, ot3_bar_opentherm);
}

void Bar::refresh(const View& view) {
    set_text(address_, address_text(view.network));
    set_lit(wifi_, !view.network.station_address.empty());
    const RoomSensorView& sensor = view.room_sensor;
    set_lit(bluetooth_, sensor.source == SensorSource::Bluetooth && sensor.works && !sensor.on_fallback);
    set_lit(opentherm_, view.boiler.link == BoilerLink::Answering && !view.boiler.fault && !view.boiler.service);
}

}  // namespace ot3::screen
