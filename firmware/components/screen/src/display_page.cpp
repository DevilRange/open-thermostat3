#include "ot3/screen/display_page.h"

#include <limits>

#include "assets.h"
#include "ot3/screen/line_text.h"
#include "palette.h"
#include "panel_page.h"
#include "texts.h"
#include "widgets.h"

namespace ot3::screen {
namespace {

constexpr lv_coord_t kFullWidth = LV_PCT(100);
constexpr Padding kPanelPadding{.top = 8, .right = 16, .bottom = 16, .left = 16};
constexpr lv_coord_t kSliderRowHeight = 38;
constexpr lv_coord_t kSliderGap = 8;
constexpr lv_coord_t kSliderWidth = 360;
constexpr lv_coord_t kSliderHeight = 24;
constexpr lv_coord_t kTimeRowHeight = 48;
constexpr Padding kTimePadding{.top = 0, .right = 0, .bottom = 0, .left = 8};
constexpr lv_coord_t kTimeGap = 16;
constexpr lv_coord_t kStepButtonWidth = 36;
constexpr Padding kStepButtonPadding{.top = 8, .right = 12, .bottom = 8, .left = 12};
constexpr lv_coord_t kDigitsWidth = 70;
constexpr std::uint8_t kDigits = 3;
constexpr std::uint8_t kHighest = std::numeric_limits<std::uint8_t>::max();
constexpr FlexPlacement kAtBothEnds{
    .main = LV_FLEX_ALIGN_SPACE_BETWEEN,
    .cross = LV_FLEX_ALIGN_CENTER,
    .lines = LV_FLEX_ALIGN_CENTER,
};

void add_text(lv_obj_t* parent, const char* text) {
    lv_label_set_text_static(add_label(parent, fonts::kDefault, palette::kPanelText), text);
}

[[nodiscard]] lv_obj_t* add_row(lv_obj_t* panel, lv_coord_t height) {
    lv_obj_t* row = add_box(panel, kFullWidth, height);
    set_row(row, kAtBothEnds);
    return row;
}

[[nodiscard]] lv_obj_t* add_slider(lv_obj_t* panel, const char* caption) {
    add_text(panel, caption);
    lv_obj_t* row = add_row(panel, kSliderRowHeight);
    set_gap(row, 0, kSliderGap);
    lv_obj_t* slider = lv_slider_create(row);
    lv_obj_set_size(slider, kSliderWidth, kSliderHeight);
    lv_slider_set_range(slider, 0, kHighest);
    lv_obj_set_style_bg_color(slider, lv_color_hex(palette::kSliderTrack), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(slider, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(slider, lv_color_hex(palette::kKnob), LV_PART_KNOB);
    return slider;
}

[[nodiscard]] lv_obj_t* add_number(lv_obj_t* row) {
    lv_obj_t* number = lv_label_create(row);
    lv_obj_set_style_text_font(number, &fonts::kSettingNumber, LV_PART_MAIN);
    return number;
}

[[nodiscard]] lv_obj_t* add_time_box(lv_obj_t* panel, const char* caption, lv_flex_align_t lines) {
    lv_obj_t* row = add_row(panel, kTimeRowHeight);
    add_text(row, caption);
    lv_obj_t* box = add_box(row, LV_SIZE_CONTENT, kTimeRowHeight);
    set_row(box, {.main = LV_FLEX_ALIGN_START, .cross = LV_FLEX_ALIGN_CENTER, .lines = lines});
    set_padding(box, kTimePadding);
    set_gap(box, 0, kTimeGap);
    return box;
}

[[nodiscard]] lv_obj_t* add_step_button(lv_obj_t* box, const char* sign) {
    lv_obj_t* button = lv_btn_create(box);
    lv_obj_set_size(button, kStepButtonWidth, LV_SIZE_CONTENT);
    set_padding(button, kStepButtonPadding);
    lv_obj_set_style_bg_opa(button, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_color(button, lv_color_hex(palette::kStepButton), LV_PART_MAIN);
    lv_obj_set_style_border_width(button, 1, LV_PART_MAIN);
    lv_obj_t* label = add_label(button, fonts::kSettingNumber, palette::kStepButton);
    lv_label_set_text_static(label, sign);
    lv_obj_center(label);
    return button;
}

[[nodiscard]] lv_obj_t* add_digits(lv_obj_t* box) {
    lv_obj_t* digits = lv_spinbox_create(box);
    // Before size and font: with them LVGL starts to scroll its first five digits, and never ends that.
    lv_spinbox_set_digit_format(digits, kDigits, 0);
    lv_spinbox_set_range(digits, 0, kHighest);
    lv_obj_set_size(digits, kDigitsWidth, LV_SIZE_CONTENT);
    lv_obj_set_style_text_font(digits, &fonts::kSettingNumber, LV_PART_MAIN);
    return digits;
}

}  // namespace

BrightnessSlider::BrightnessSlider(lv_obj_t* panel, const char* caption, Actions& actions, StoreByte store)
    : actions_(actions),
      store_(store),
      slider_(add_slider(panel, caption)),
      number_(add_number(lv_obj_get_parent(slider_))) {
    on_event<&BrightnessSlider::moved>(slider_, LV_EVENT_VALUE_CHANGED, this);
}

void BrightnessSlider::show(std::uint8_t value) {
    if (lv_obj_has_state(slider_, LV_STATE_PRESSED)) {
        if (lv_slider_get_value(slider_) != value) {
            moved();  // the finger wins over a value that arrives from elsewhere
        }
        return;
    }
    lv_slider_set_value(slider_, value, LV_ANIM_OFF);
    set_text(number_, LineText().append_whole(value));
}

void BrightnessSlider::moved() {
    const auto value = static_cast<std::uint8_t>(lv_slider_get_value(slider_));
    set_text(number_, LineText().append_whole(value));
    (actions_.*store_)(value);
}

SecondsBox::SecondsBox(lv_obj_t* panel, const char* caption, lv_flex_align_t lines, Actions& actions, StoreByte store)
    : actions_(actions),
      store_(store),
      box_(add_time_box(panel, caption, lines)),
      minus_(add_step_button(box_, texts::kMinus)),
      digits_(add_digits(box_)),
      plus_(add_step_button(box_, texts::kPlus)) {
    // Unlike "-" and "+" of a Dial: the release after a long press does not count.
    on_event<&SecondsBox::step_down>(minus_, LV_EVENT_SHORT_CLICKED, this);
    on_event<&SecondsBox::step_down>(minus_, LV_EVENT_LONG_PRESSED_REPEAT, this);
    on_event<&SecondsBox::step_up>(plus_, LV_EVENT_SHORT_CLICKED, this);
    on_event<&SecondsBox::step_up>(plus_, LV_EVENT_LONG_PRESSED_REPEAT, this);
}

void SecondsBox::show(std::uint8_t seconds) {
    if (lv_spinbox_get_value(digits_) != seconds) {
        lv_spinbox_set_value(digits_, seconds);
    }
}

// LVGL ends at the limits: 200 + 100 gives 255.
void SecondsBox::step_down() {
    const std::int32_t before = lv_spinbox_get_value(digits_);
    lv_spinbox_decrement(digits_);
    store_change(before);
}
void SecondsBox::step_up() {
    const std::int32_t before = lv_spinbox_get_value(digits_);
    lv_spinbox_increment(digits_);
    store_change(before);
}

void SecondsBox::store_change(std::int32_t before) {
    const std::int32_t seconds = lv_spinbox_get_value(digits_);
    if (seconds != before) {
        (actions_.*store_)(static_cast<std::uint8_t>(seconds));
    }
}

DisplayPage::DisplayPage(lv_obj_t* content, Actions& actions)
    : Page(add_panel_page(content)),
      actions_(actions),
      panel_(
          add_panel(container(), texts::kDisplayTitle, kPanelPadding,
                    {.main = LV_FLEX_ALIGN_START, .cross = LV_FLEX_ALIGN_START, .lines = LV_FLEX_ALIGN_SPACE_BETWEEN})),
      active_(panel_, texts::kBrightness, actions, &Actions::set_brightness),
      dimmed_(panel_, texts::kDimmedBrightness, actions, &Actions::set_dimmed_brightness),
      dim_time_(panel_, texts::kDimTime, LV_FLEX_ALIGN_CENTER, actions, &Actions::set_dim_time),
      off_time_(panel_, texts::kOffTime, LV_FLEX_ALIGN_START, actions, &Actions::set_off_time) {
    lv_obj_set_style_bg_color(active_.element(), lv_color_hex(palette::kActiveBrightness), LV_PART_INDICATOR);
    on_event<&DisplayPage::dimmed_touched>(dimmed_.element(), LV_EVENT_PRESSED, this);
    on_event<&DisplayPage::dimmed_released>(dimmed_.element(), LV_EVENT_RELEASED, this);
    on_event<&DisplayPage::dimmed_released>(dimmed_.element(), LV_EVENT_PRESS_LOST, this);
}

void DisplayPage::refresh(const View& view) {
    const DisplayView& display = view.display;
    active_.show(display.brightness);
    dimmed_.show(display.dimmed_brightness);
    dim_time_.show(display.dim_after_s);
    off_time_.show(display.off_after_s);
}

}  // namespace ot3::screen
