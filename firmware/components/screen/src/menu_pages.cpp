#include "ot3/screen/menu_pages.h"

#include "assets.h"
#include "climate.h"
#include "palette.h"
#include "texts.h"
#include "widgets.h"

namespace ot3::screen {
namespace {

constexpr lv_coord_t kPageWidth = 448;
constexpr lv_coord_t kPageHeight = LV_PCT(100);
constexpr lv_coord_t kGap = 8;
constexpr Padding kPadding{.top = 8, .right = 8, .bottom = 8, .left = 8};
constexpr lv_coord_t kWifiSignWidth = 86;
constexpr lv_coord_t kWifiSignHeight = 90;
constexpr lv_coord_t kWifiNameX = 1;
constexpr lv_coord_t kWifiNameY = -60;
constexpr std::int32_t kWifiSignOn = 100;

[[nodiscard]] lv_obj_t* add_menu_page(lv_obj_t* content) {
    lv_obj_t* page = add_container(content, kPageWidth, kPageHeight);
    lv_obj_center(page);
    set_padding(page, kPadding);
    set_row(page, {.main = LV_FLEX_ALIGN_START, .cross = LV_FLEX_ALIGN_START, .lines = LV_FLEX_ALIGN_START});
    lv_obj_set_flex_flow(page, LV_FLEX_FLOW_ROW_WRAP);
    set_gap(page, kGap, kGap);
    return page;
}

// As the original: a slider with the icon as track (dark) and as indicator (white); only its two ends are used.
[[nodiscard]] lv_obj_t* add_wifi_sign(const MenuTile& tile) {
    add_caption(tile, texts::kWifiTile);
    lv_obj_t* sign = lv_slider_create(tile.element());
    lv_obj_set_size(sign, kWifiSignWidth, kWifiSignHeight);
    lv_obj_center(sign);
    lv_obj_clear_flag(sign, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(sign, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_bg_img_src(sign, &ot3_menu_wifi, LV_PART_MAIN);
    lv_obj_set_style_bg_img_recolor(sign, lv_color_hex(palette::kPressed), LV_PART_MAIN);
    lv_obj_set_style_bg_img_recolor_opa(sign, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(sign, LV_OPA_TRANSP, LV_PART_INDICATOR);
    lv_obj_set_style_bg_img_src(sign, &ot3_menu_wifi, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(sign, LV_OPA_TRANSP, LV_PART_KNOB);
    return sign;
}

[[nodiscard]] lv_obj_t* add_wifi_name(const MenuTile& tile) {
    lv_obj_t* name = lv_label_create(tile.element());
    lv_obj_align(name, LV_ALIGN_CENTER, kWifiNameX, kWifiNameY);
    return name;
}

[[nodiscard]] const lv_img_dsc_t& icon_of(SensorSource source) {
    switch (source) {
        case SensorSource::Mqtt:
            return ot3_sensor_mqtt;
        case SensorSource::Bluetooth:
            return ot3_sensor_bluetooth;
        case SensorSource::External:
            return ot3_sensor_external;
        case SensorSource::BuiltIn:
            break;
    }
    return ot3_sensor_builtin;
}

[[nodiscard]] LineText network_text(const NetworkView& network) {
    LineText text;
    if (!network.stored_name) {
        text.append(texts::kNetworkUnreadable);
    } else if (network.stored_name->empty()) {
        text.append(texts::kNoNetwork);
    } else {
        text.append(*network.stored_name);
        if (network.station_address.empty()) {
            text.append(texts::kNetworkDisconnected);
        }
    }
    return text;
}

}  // namespace

ClimateMenu::ClimateMenu(lv_obj_t* content, Navigator& navigator, const Corrections& corrections)
    : Page(add_menu_page(content)),
      corrections_(corrections),
      heating_(container(), PageName::Heating, navigator, texts::kHeatingTile, palette::kHeatTarget),
      water_(container(), PageName::Water, navigator, texts::kWaterTile, palette::kWater),
      sensor_(container(), PageName::Sensor, navigator, texts::kSensorTile, ot3_sensor_builtin),
      schedule_(container(), PageName::Schedule, navigator, texts::kScheduleTile, ot3_menu_schedule) {
    heating_.show_ring_color(palette::kHeatTarget);  // until the first refresh
}

void ClimateMenu::refresh(const View& view) {
    const HeatingView& heating = view.heating;
    const float heating_target_c = heating_target(heating);
    heating_.show_target(heating_scale(heating), heating_target_c);
    heating_.show_ring_color(heating_colors(heating.mode).ring);
    heating_.show_texts(measured_text(heating_temperature(heating), corrections_.unknown_as_dashes),
                        temperature_text(heating_target_c, 1));

    const WaterView& water = view.water;
    water_.show_target(water_scale(water), water.target_c);
    water_.show_ring_color(water_ring_color(water));
    water_.show_texts(measured_text(water.temperature_c, corrections_.unknown_as_dashes),
                      temperature_text(water.target_c, 0));

    sensor_.show_icon(icon_of(view.room_sensor.source));
}

DeviceMenu::DeviceMenu(lv_obj_t* content, Navigator& navigator)
    : Page(add_menu_page(content)),
      wifi_(container(), PageName::Wifi, navigator),
      wifi_sign_(add_wifi_sign(wifi_)),
      wifi_name_(add_wifi_name(wifi_)),
      display_(container(), PageName::Display, navigator, texts::kDisplayTile, ot3_menu_display),
      info_(container(), PageName::Info, navigator, texts::kInfoTile, ot3_menu_sysinfo),
      reset_(container(), PageName::Reset, navigator, texts::kResetTile, ot3_menu_reset) {}

void DeviceMenu::refresh(const View& view) {
    lv_slider_set_value(wifi_sign_, view.network.station_address.empty() ? 0 : kWifiSignOn, LV_ANIM_OFF);
    set_text(wifi_name_, network_text(view.network));
}

}  // namespace ot3::screen
