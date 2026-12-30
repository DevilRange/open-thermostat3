#include "ot3/screen/sensor_page.h"

#include <string_view>

#include "assets.h"
#include "option_list.h"
#include "palette.h"
#include "panel_page.h"
#include "texts.h"
#include "widgets.h"

namespace ot3::screen {
namespace {

constexpr lv_coord_t kFullWidth = LV_PCT(100);
constexpr Padding kPanelPadding{.top = 8, .right = 8, .bottom = 8, .left = 8};
constexpr Padding kTilesPadding{.top = 40, .right = 0, .bottom = 20, .left = 0};
constexpr lv_coord_t kTileGapY = 20;
constexpr lv_coord_t kTileGapX = 40;
constexpr lv_coord_t kTileWidth = 100;
constexpr lv_coord_t kTileHeight = 90;
constexpr lv_coord_t kCaptionGap = 8;
constexpr Padding kRowPadding{.top = 0, .right = 16, .bottom = 0, .left = 16};
constexpr FlexPlacement kCentered{
    .main = LV_FLEX_ALIGN_CENTER,
    .cross = LV_FLEX_ALIGN_CENTER,
    .lines = LV_FLEX_ALIGN_CENTER,
};
// Of the grey that is mixed into the white icon.
constexpr lv_opa_t kChosenOpacity = 0;
constexpr lv_opa_t kOtherOpacity = 200;

[[nodiscard]] lv_obj_t* add_tiles(lv_obj_t* panel) {
    lv_obj_t* tiles = add_box(panel, kFullWidth, LV_SIZE_CONTENT);
    set_row(tiles, kCentered);
    lv_obj_set_flex_flow(tiles, LV_FLEX_FLOW_ROW_WRAP);
    set_padding(tiles, kTilesPadding);
    set_gap(tiles, kTileGapY, kTileGapX);
    return tiles;
}

[[nodiscard]] lv_obj_t* add_tile(lv_obj_t* tiles) {
    lv_obj_t* tile = add_box(tiles, kTileWidth, kTileHeight);
    lv_obj_add_flag(tile, LV_OBJ_FLAG_CLICKABLE);
    set_row(tile, kCentered);
    lv_obj_set_flex_flow(tile, LV_FLEX_FLOW_COLUMN_WRAP);
    set_gap(tile, kCaptionGap, 0);
    return tile;
}

[[nodiscard]] lv_obj_t* add_tile_icon(lv_obj_t* tile, const lv_img_dsc_t& icon) {
    lv_obj_t* image = lv_img_create(tile);
    lv_img_set_src(image, &icon);
    lv_obj_clear_flag(image, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_img_recolor(image, lv_color_hex(palette::kNotChosen), LV_PART_MAIN);
    lv_obj_set_style_img_recolor_opa(image, LV_OPA_COVER, LV_PART_MAIN);
    return image;
}

[[nodiscard]] lv_obj_t* add_bluetooth_row(lv_obj_t* panel) {
    lv_obj_t* row = add_list_row(panel, kRowPadding);
    set_visible(row, false);
    return row;
}

}  // namespace

SourceTile::SourceTile(lv_obj_t* tiles, SensorSource source, const char* caption, const lv_img_dsc_t& icon,
                       Actions& actions)
    : actions_(actions),
      source_(source),
      tile_(add_tile(tiles)),
      icon_(add_tile_icon(tile_, icon)),
      caption_(add_label(tile_, fonts::kDefault, palette::kNotChosen)) {
    lv_label_set_text_static(caption_, caption);
    on_event<&SourceTile::tapped>(tile_, LV_EVENT_CLICKED, this);
}

void SourceTile::show_chosen(SensorSource chosen) {
    const bool is_chosen = chosen == source_;
    set_recolor_opacity(icon_, is_chosen ? kChosenOpacity : kOtherOpacity);
    set_text_color(caption_, is_chosen ? palette::kChosen : palette::kNotChosen);
}

void SourceTile::tapped() {
    actions_.set_sensor_source(source_);
}

SensorPage::SensorPage(lv_obj_t* content, Actions& actions, const Corrections& corrections)
    : Page(add_panel_page(content)),
      actions_(actions),
      corrections_(corrections),
      panel_(add_panel(container(), texts::kSensorTitle, kPanelPadding,
                       {.main = LV_FLEX_ALIGN_CENTER, .cross = LV_FLEX_ALIGN_CENTER, .lines = LV_FLEX_ALIGN_START})),
      tiles_(add_tiles(panel_)),
      built_in_(tiles_, SensorSource::BuiltIn, texts::kBuiltIn, ot3_sensor_builtin, actions),
      external_(tiles_, SensorSource::External, texts::kExternal, ot3_sensor_external, actions),
      mqtt_(tiles_, SensorSource::Mqtt, texts::kMqtt, ot3_sensor_mqtt, actions),
      bluetooth_(tiles_, SensorSource::Bluetooth, texts::kBluetooth, ot3_sensor_bluetooth, actions),
      bluetooth_row_(add_bluetooth_row(panel_)),
      list_(add_option_list(bluetooth_row_)),
      arrow_(bluetooth_row_) {
    on_event<&SensorPage::chosen>(list_, LV_EVENT_VALUE_CHANGED, this);
    on_event<&SensorPage::arrow_tapped>(arrow_.element(), LV_EVENT_CLICKED, this);
}

void SensorPage::refresh(const View& view) {
    source_ = view.room_sensor.source;
    built_in_.show_chosen(source_);
    external_.show_chosen(source_);
    mqtt_.show_chosen(source_);
    bluetooth_.show_chosen(source_);
    set_visible(bluetooth_row_, source_ == SensorSource::Bluetooth);
    arrow_.show_scanning(view.bluetooth.is_scanning);
    if (source_ != SensorSource::Bluetooth) {
        return;
    }
    const bool is_view_outdated = start_first_scan();
    if (!lv_dropdown_is_open(list_)) {
        fill_list(view.bluetooth, !is_view_outdated);
    }
    if (corrections_.sensor_stored_at_choice) {
        show_stored(view.bluetooth.stored_address);
    }
}

// As the original: one by itself per start of the device.
bool SensorPage::start_first_scan() {
    if (has_scanned_) {
        return false;
    }
    has_scanned_ = true;
    return actions_.start_bluetooth_scan();
}

// As the original: the list only grows, also while the page is closed. Only the arrow empties it.
void SensorPage::fill_list(const BluetoothView& bluetooth, bool with_found) {
    add_option(list_, bluetooth.stored_address);
    if (with_found) {
        for (const std::string_view address : bluetooth.found) {
            add_option(list_, address);
        }
    }
}

void SensorPage::show_stored(std::string_view address) {
    const std::string_view text = address.empty() ? texts::kChooseSensor : address;
    if (field_text_.view() != text) {
        field_text_ = LineText().append(text);
        lv_dropdown_set_text(list_, field_text_.c_str());
        lv_obj_invalidate(list_);
    }
    if (!lv_dropdown_is_open(list_)) {
        lv_dropdown_set_selected_highlight(list_, !address.empty());
        choose_option(list_, address);
    }
}

void SensorPage::arrow_tapped() {
    if (actions_.start_bluetooth_scan()) {
        clear_options(list_);  // it is closed: LVGL has done that when the finger touched the arrow
    }
}

void SensorPage::chosen() {
    if (corrections_.sensor_stored_at_choice) {
        store_choice();
    }
}

// The original stores the line in the field, also if nobody chose it: with nothing stored before the first address
// found, perhaps the sensor of a neighbour (B132).
void SensorPage::left() {
    if (!corrections_.sensor_stored_at_choice) {
        store_choice();
    }
}

void SensorPage::store_choice() {
    const LineText address = chosen_option(list_);
    if (source_ == SensorSource::Bluetooth && !address.view().empty()) {
        actions_.set_bluetooth_sensor(address.view());
    }
}

}  // namespace ot3::screen
