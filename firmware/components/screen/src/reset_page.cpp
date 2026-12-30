#include "ot3/screen/reset_page.h"

#include "palette.h"
#include "panel_page.h"
#include "texts.h"
#include "widgets.h"

namespace ot3::screen {
namespace {

constexpr lv_coord_t kFullWidth = LV_PCT(100);
constexpr Padding kPadding{.top = 8, .right = 8, .bottom = 8, .left = 8};
constexpr lv_coord_t kButtonGap = 16;
constexpr lv_coord_t kButtonHeight = 50;
constexpr FlexPlacement kAtStart{
    .main = LV_FLEX_ALIGN_START,
    .cross = LV_FLEX_ALIGN_START,
    .lines = LV_FLEX_ALIGN_START,
};

[[nodiscard]] lv_obj_t* add_column(lv_obj_t* page) {
    lv_obj_t* column = add_box(add_panel(page, texts::kResetTitle, kPadding, kAtStart), kFullWidth, LV_SIZE_CONTENT);
    set_row(column, kAtStart);
    lv_obj_set_flex_flow(column, LV_FLEX_FLOW_ROW_WRAP);
    set_padding(column, kPadding);
    set_gap(column, kButtonGap, 0);
    return column;
}

}  // namespace

ResetButton::ResetButton(lv_obj_t* column, const char* text, const char* message, ResetKind kind, Actions& actions,
                         Navigator& navigator)
    : actions_(actions), navigator_(navigator), kind_(kind), message_(message) {
    lv_obj_t* button = lv_btn_create(column);
    lv_obj_set_size(button, kFullWidth, kButtonHeight);
    lv_obj_set_style_bg_color(button, lv_color_hex(palette::kTile), LV_PART_MAIN);
    lv_obj_set_style_border_color(button, lv_color_hex(palette::kTileBorder), LV_PART_MAIN);
    lv_obj_set_style_border_width(button, 1, LV_PART_MAIN);
    lv_obj_t* label = lv_label_create(button);
    lv_label_set_text_static(label, text);
    lv_obj_center(label);
    on_event<&ResetButton::tapped>(button, LV_EVENT_CLICKED, this);
}

void ResetButton::tapped() {
    navigator_.announce_restart(message_);
    actions_.reset(kind_);
}

ResetPage::ResetPage(lv_obj_t* content, Actions& actions, Navigator& navigator)
    : Page(add_panel_page(content)),
      column_(add_column(container())),
      everything_(column_, texts::kResetEverything, texts::kResetEverything, ResetKind::Everything, actions, navigator),
      wifi_(column_, texts::kResetWifi, texts::kResetWifi, ResetKind::Wifi, actions, navigator),
      settings_(column_, texts::kResetSettings, texts::kResetSettings, ResetKind::Settings, actions, navigator),
      restart_(column_, texts::kRestart, "", ResetKind::RestartOnly, actions, navigator) {}

}  // namespace ot3::screen
