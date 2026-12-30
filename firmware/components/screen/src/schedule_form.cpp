#include "ot3/screen/schedule_form.h"

#include <cstddef>
#include <cstdint>

#include "assets.h"
#include "ot3/screen/line_text.h"
#include "palette.h"
#include "panel_page.h"
#include "texts.h"
#include "widgets.h"

namespace ot3::screen {
namespace {

constexpr lv_coord_t kFull = LV_PCT(100);
constexpr lv_coord_t kTitleHeight = 50;
constexpr Padding kPagePadding{.top = 4, .right = 4, .bottom = 4, .left = 4};
constexpr lv_coord_t kRingSize = 222;
constexpr lv_coord_t kRingThickness = 16;
constexpr Padding kRingPadding{.top = 4, .right = 0, .bottom = 0, .left = 4};
constexpr std::int16_t kLowestTenthsC = 50;
constexpr std::int16_t kHighestTenthsC = 300;
constexpr float kTenthsPerDegree = 10.0F;
constexpr lv_coord_t kRollerHeight = 48;
constexpr std::size_t kHours = 24;
constexpr std::size_t kMinutes = 60;
constexpr Padding kButtonsPadding{.top = 4, .right = 0, .bottom = 4, .left = 0};
constexpr lv_coord_t kButtonWidth = 100;
constexpr lv_coord_t kButtonHeight = 48;
constexpr FlexPlacement kCentered{
    .main = LV_FLEX_ALIGN_CENTER,
    .cross = LV_FLEX_ALIGN_CENTER,
    .lines = LV_FLEX_ALIGN_CENTER,
};
constexpr lv_style_selector_t kCheckedItems = selector(LV_PART_ITEMS, LV_STATE_CHECKED);
constexpr lv_style_selector_t kCheckedIndicator = selector(LV_PART_INDICATOR, LV_STATE_CHECKED);

// "00", "01", ... one per line, with a zero byte at the end.
template <std::size_t Count>
[[nodiscard]] constexpr auto two_digit_lines() {
    constexpr std::size_t kBytesPerLine = 3;
    constexpr std::size_t kBase = 10;
    std::array<char, Count * kBytesPerLine> lines{};
    for (std::size_t i = 0; i < Count; ++i) {
        lines.at(i * kBytesPerLine) = static_cast<char>('0' + (i / kBase));
        lines.at((i * kBytesPerLine) + 1) = static_cast<char>('0' + (i % kBase));
        lines.at((i * kBytesPerLine) + 2) = i + 1 < Count ? '\n' : '\0';
    }
    return lines;
}
constexpr auto kHourLines = two_digit_lines<kHours>();
constexpr auto kMinuteLines = two_digit_lines<kMinutes>();

// A tab view with one tab, whose name is the title.
[[nodiscard]] lv_obj_t* add_form(lv_obj_t* panel) {
    lv_obj_t* form = lv_tabview_create(panel, LV_DIR_TOP, kTitleHeight);
    lv_obj_center(form);
    lv_obj_add_flag(form, LV_OBJ_FLAG_FLOATING);
    lv_obj_add_flag(form, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(form, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t* title = lv_tabview_get_tab_btns(form);
    lv_obj_set_style_text_color(title, lv_color_hex(palette::kPanelText), kCheckedItems);
    lv_obj_set_style_text_font(title, &fonts::kTitle, kCheckedItems);
    lv_obj_set_style_bg_color(title, lv_color_hex(palette::kPressed), kCheckedItems);
    lv_obj_set_style_bg_opa(title, LV_OPA_COVER, kCheckedItems);
    lv_obj_set_style_border_width(title, 0, kCheckedItems);
    return form;
}

[[nodiscard]] lv_obj_t* add_page(lv_obj_t* form) {
    lv_obj_t* page = lv_tabview_add_tab(form, texts::kFormTitle);
    set_row(page, {.main = LV_FLEX_ALIGN_START, .cross = LV_FLEX_ALIGN_CENTER, .lines = LV_FLEX_ALIGN_SPACE_BETWEEN});
    lv_obj_set_flex_flow(page, LV_FLEX_FLOW_ROW_WRAP);
    set_padding(page, kPagePadding);
    return page;
}

[[nodiscard]] lv_obj_t* add_day_box(lv_obj_t* row, const char* name) {
    lv_obj_t* box = lv_checkbox_create(row);
    lv_checkbox_set_text_static(box, name);
    lv_obj_set_style_border_width(box, 0, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(box, lv_color_hex(palette::kTickBox), kCheckedIndicator);
    return box;
}

[[nodiscard]] std::array<lv_obj_t*, kDaysPerWeek> add_day_boxes(lv_obj_t* page) {
    lv_obj_t* row = add_box(page, kFull, LV_SIZE_CONTENT);
    set_row(row, {.main = LV_FLEX_ALIGN_SPACE_BETWEEN, .cross = LV_FLEX_ALIGN_START, .lines = LV_FLEX_ALIGN_CENTER});
    set_padding(row, kPagePadding);
    std::array<lv_obj_t*, kDaysPerWeek> days{};
    for (std::size_t i = 0; i < days.size(); ++i) {
        days.at(i) = add_day_box(row, texts::kDays.at(i));
    }
    return days;
}

[[nodiscard]] lv_obj_t* add_values_row(lv_obj_t* page) {
    lv_obj_t* row = add_box(page, kFull, LV_SIZE_CONTENT);
    set_row(row, {.main = LV_FLEX_ALIGN_SPACE_AROUND, .cross = LV_FLEX_ALIGN_CENTER, .lines = LV_FLEX_ALIGN_CENTER});
    return row;
}

[[nodiscard]] lv_obj_t* add_ring(lv_obj_t* row) {
    lv_obj_t* ring = lv_arc_create(row);
    lv_obj_set_size(ring, kRingSize, kRingSize);
    set_row(ring, kCentered);
    set_padding(ring, kRingPadding);
    lv_arc_set_range(ring, kLowestTenthsC, kHighestTenthsC);
    lv_arc_set_value(ring, kLowestTenthsC);
    lv_obj_set_style_arc_width(ring, kRingThickness, LV_PART_MAIN);
    lv_obj_set_style_arc_width(ring, kRingThickness, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(ring, lv_color_hex(palette::kPressed), LV_PART_MAIN);
    lv_obj_set_style_arc_color(ring, lv_color_hex(palette::kHeatTarget), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(ring, lv_color_hex(palette::kKnob), LV_PART_KNOB);
    return ring;
}

[[nodiscard]] lv_obj_t* add_value_text(lv_obj_t* parent, const lv_font_t& font) {
    lv_obj_t* label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, &font, LV_PART_MAIN);
    return label;
}

[[nodiscard]] lv_obj_t* add_roller(lv_obj_t* row, const char* lines) {
    lv_obj_t* roller = lv_roller_create(row);
    lv_roller_set_options(roller, lines, LV_ROLLER_MODE_NORMAL);
    lv_obj_set_size(roller, LV_SIZE_CONTENT, kRollerHeight);
    lv_obj_set_style_text_font(roller, &fonts::kTimeRoller, LV_PART_MAIN);
    lv_obj_set_style_bg_color(roller, lv_color_hex(palette::kPressed), LV_PART_SELECTED);
    lv_obj_set_style_bg_opa(roller, LV_OPA_COVER, LV_PART_SELECTED);
    return roller;
}

[[nodiscard]] lv_obj_t* add_minute_roller(lv_obj_t* row) {
    lv_obj_t* colon = add_value_text(row, fonts::kTimeRoller);
    lv_label_set_text_static(colon, texts::kColon);
    lv_obj_add_flag(colon, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    return add_roller(row, kMinuteLines.data());
}

[[nodiscard]] lv_obj_t* add_button(lv_obj_t* row, const char* text) {
    lv_obj_t* button = lv_btn_create(row);
    lv_obj_set_size(button, kButtonWidth, kButtonHeight);
    set_row(button, kCentered);
    lv_obj_set_style_bg_opa(button, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_border_color(button, lv_color_hex(palette::kStepButton), LV_PART_MAIN);
    lv_obj_set_style_border_width(button, 1, LV_PART_MAIN);
    lv_label_set_text_static(add_label(button, fonts::kDefault, palette::kStepButton), text);
    return button;
}

}  // namespace

ScheduleForm::ScheduleForm(lv_obj_t* panel, Actions& actions)
    : actions_(actions),
      form_(add_form(panel)),
      page_(add_page(form_)),
      days_(add_day_boxes(page_)),
      values_(add_values_row(page_)),
      ring_(add_ring(values_)),
      temperature_(add_value_text(ring_, fonts::kFormTemperature)),
      hour_(add_roller(values_, kHourLines.data())),
      minute_(add_minute_roller(values_)) {
    ring_turned();
    on_event<&ScheduleForm::ring_turned>(ring_, LV_EVENT_VALUE_CHANGED, this);
    lv_obj_t* buttons = add_box(page_, kFull, LV_SIZE_CONTENT);
    set_row(buttons, {.main = LV_FLEX_ALIGN_SPACE_AROUND, .cross = LV_FLEX_ALIGN_START, .lines = LV_FLEX_ALIGN_START});
    set_padding(buttons, kButtonsPadding);
    on_event<&ScheduleForm::add_tapped>(add_button(buttons, texts::kAdd), LV_EVENT_CLICKED, this);
    on_event<&ScheduleForm::close>(add_button(buttons, texts::kCancel), LV_EVENT_CLICKED, this);
}

void ScheduleForm::open(Weekday day) {
    for (std::size_t i = 0; i < days_.size(); ++i) {
        set_checked(days_.at(i), i == static_cast<std::size_t>(day));
    }
    lv_tabview_rename_tab(form_, 0, texts::kFormTitle);
    set_visible(form_, true);
}

void ScheduleForm::ring_turned() {
    set_text(temperature_, temperature_text(static_cast<float>(lv_arc_get_value(ring_)) / kTenthsPerDegree, 1));
}

void ScheduleForm::add_tapped() {
    NewSchedulePoint point{
        .hour = static_cast<std::uint8_t>(lv_roller_get_selected(hour_)),
        .minute = static_cast<std::uint8_t>(lv_roller_get_selected(minute_)),
        .temperature_tenths_c = lv_arc_get_value(ring_),
    };
    for (std::size_t i = 0; i < days_.size(); ++i) {
        point.days.at(i) = lv_obj_has_state(days_.at(i), LV_STATE_CHECKED);
    }
    if (actions_.add_schedule_point(point)) {
        close();
    } else {
        lv_tabview_rename_tab(form_, 0, texts::kScheduleFull);
    }
}

void ScheduleForm::close() {
    set_visible(form_, false);
}

}  // namespace ot3::screen
