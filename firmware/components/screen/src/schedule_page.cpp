#include "ot3/screen/schedule_page.h"

#include <algorithm>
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

constexpr lv_coord_t kFullWidth = LV_PCT(100);
constexpr Padding kPanelPadding{.top = 8, .right = 8, .bottom = 8, .left = 8};
constexpr lv_coord_t kSwitchX = 80;
constexpr lv_coord_t kTabsHeight = 300;
constexpr lv_coord_t kTabHeight = 50;
constexpr Padding kDayPadding{.top = 4, .right = 0, .bottom = 4, .left = 0};
constexpr lv_coord_t kDayGap = 4;
constexpr lv_coord_t kRowHeight = 50;
constexpr lv_coord_t kTimeFromRight = 350;
constexpr lv_coord_t kTemperatureFromRight = 180;
constexpr lv_coord_t kButtonSize = 48;
constexpr lv_coord_t kDeleteX = -20;
constexpr lv_coord_t kAddRowHeight = 50;

[[nodiscard]] lv_obj_t* add_title_switch(const lv_obj_t* panel) {
    lv_obj_t* title_box = lv_obj_get_child(panel, 0);
    lv_obj_t* on_off = add_switch(title_box);
    lv_obj_move_background(on_off);  // before the title, as in the original
    lv_obj_add_flag(on_off, LV_OBJ_FLAG_FLOATING);
    lv_obj_align(on_off, LV_ALIGN_CENTER, kSwitchX, 0);
    return on_off;
}

[[nodiscard]] lv_obj_t* add_tabs(lv_obj_t* panel) {
    lv_obj_t* tabs = lv_tabview_create(panel, LV_DIR_TOP, kTabHeight);
    lv_obj_set_size(tabs, kFullWidth, kTabsHeight);
    lv_obj_clear_flag(tabs, LV_OBJ_FLAG_SCROLLABLE);
    return tabs;
}

[[nodiscard]] lv_obj_t* add_day(lv_obj_t* tabs, const char* name) {
    lv_obj_t* day = lv_tabview_add_tab(tabs, name);
    set_row(day, {.main = LV_FLEX_ALIGN_START, .cross = LV_FLEX_ALIGN_START, .lines = LV_FLEX_ALIGN_START});
    lv_obj_set_flex_flow(day, LV_FLEX_FLOW_ROW_WRAP);
    set_padding(day, kDayPadding);
    set_gap(day, kDayGap, kDayGap);
    return day;
}

[[nodiscard]] std::array<lv_obj_t*, kDaysPerWeek> add_days(lv_obj_t* tabs) {
    std::array<lv_obj_t*, kDaysPerWeek> days{};
    for (std::size_t i = 0; i < days.size(); ++i) {
        days.at(i) = add_day(tabs, texts::kDays.at(i));
    }
    return days;
}

// The place of the text is the padding at its right.
lv_obj_t* add_row_text(lv_obj_t* row, const LineText& text, lv_coord_t from_right) {
    lv_obj_t* label = lv_label_create(row);
    lv_label_set_text(label, text.c_str());
    lv_obj_set_style_text_font(label, &fonts::kScheduleRow, LV_PART_MAIN);
    set_padding(label, {.top = 0, .right = from_right, .bottom = 0, .left = 0});
    lv_obj_align(label, LV_ALIGN_RIGHT_MID, 0, 0);
    return label;
}

[[nodiscard]] lv_obj_t* add_icon_button(lv_obj_t* parent, const lv_img_dsc_t& icon, std::uint32_t background) {
    lv_obj_t* button = lv_imgbtn_create(parent);
    lv_imgbtn_set_src(button, LV_IMGBTN_STATE_RELEASED, nullptr, &icon, nullptr);
    style_plain_icon(button, background);
    return button;
}

[[nodiscard]] lv_obj_t* add_plus(lv_obj_t* panel) {
    lv_obj_t* row = lv_obj_create(panel);
    lv_obj_set_size(row, kFullWidth, kAddRowHeight);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(row, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_t* plus = add_icon_button(row, ot3_icon_add, palette::kBackground);
    lv_obj_set_size(plus, LV_SIZE_CONTENT, kButtonSize);
    lv_obj_center(plus);
    return plus;
}

[[nodiscard]] LineText time_text(const SchedulePoint& point, const Corrections& corrections) {
    const std::string_view none =
        corrections.incomplete_points_marked ? texts::kUnknownTime : texts::kNoTimeOfTheOriginal;
    return LineText().append(point.time.empty() ? none : point.time);
}
[[nodiscard]] LineText degrees_text(const SchedulePoint& point, const Corrections& corrections) {
    const std::string_view none =
        corrections.incomplete_points_marked ? texts::kNoDegrees : texts::kNoDegreesOfTheOriginal;
    return LineText().append(point.temperature.empty() ? none : point.temperature).append(texts::kSpacedDegrees);
}

[[nodiscard]] bool is_shown(const lv_obj_t* day, std::span<const SchedulePoint> points,
                            const Corrections& corrections) {
    if (lv_obj_get_child_cnt(day) != points.size()) {
        return false;
    }
    std::int32_t next = 0;
    return std::all_of(points.begin(), points.end(), [&](const SchedulePoint& point) {
        const lv_obj_t* row = lv_obj_get_child(day, next++);
        return time_text(point, corrections).view() == lv_label_get_text(lv_obj_get_child(row, 0)) &&
               degrees_text(point, corrections).view() == lv_label_get_text(lv_obj_get_child(row, 1));
    });
}

}  // namespace

SchedulePage::SchedulePage(lv_obj_t* content, Actions& actions, const Corrections& corrections)
    : Page(add_panel_page(content)),
      actions_(actions),
      corrections_(corrections),
      panel_(add_panel(
          container(), texts::kScheduleTitle, kPanelPadding,
          {.main = LV_FLEX_ALIGN_CENTER, .cross = LV_FLEX_ALIGN_CENTER, .lines = LV_FLEX_ALIGN_SPACE_BETWEEN})),
      switch_(add_title_switch(panel_)),
      tabs_(add_tabs(panel_)),
      days_(add_days(tabs_)),
      add_(add_plus(panel_)),
      form_(panel_, actions) {
    // As the original: an example, which stays until a readable schedule arrives.
    const std::array<SchedulePoint, 1> example = {{{.time = texts::kExampleTime, .temperature = texts::kExampleC}}};
    show_day(days_.front(), example);
    on_event<&SchedulePage::switch_tapped>(switch_, LV_EVENT_VALUE_CHANGED, this);
    on_event<&SchedulePage::open_form>(add_, LV_EVENT_CLICKED, this);
}

void SchedulePage::add_row(lv_obj_t* day, const SchedulePoint& point) {
    lv_obj_t* row = lv_obj_create(day);
    lv_obj_set_size(row, kFullWidth, kRowHeight);
    lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
    set_padding(row, kNoPadding);
    add_row_text(row, time_text(point, corrections_), kTimeFromRight);
    lv_obj_t* temperature = add_row_text(row, degrees_text(point, corrections_), kTemperatureFromRight);
    lv_obj_set_style_text_color(temperature, lv_color_hex(palette::kHeatTarget), LV_PART_MAIN);
    lv_obj_t* button = add_icon_button(row, ot3_icon_delete, palette::kDeleteButton);
    lv_obj_set_size(button, kButtonSize, kButtonSize);
    lv_obj_align(button, LV_ALIGN_RIGHT_MID, kDeleteX, 0);
    lv_obj_add_event_cb(
        button,
        [](lv_event_t* event) {
            static_cast<SchedulePage*>(lv_event_get_user_data(event))->delete_tapped(lv_event_get_target(event));
        },
        LV_EVENT_CLICKED, this);
}

// Rows are made and deleted only here, never in an event of a row, and no pointer to one is kept. As the original:
// after a change all rows of the day are made anew, and the list starts at its top again.
void SchedulePage::show_day(lv_obj_t* day, std::span<const SchedulePoint> points) {
    if (is_shown(day, points, corrections_)) {
        return;
    }
    lv_obj_clean(day);
    for (const SchedulePoint& point : points) {
        add_row(day, point);
    }
}

void SchedulePage::refresh(const View& view) {
    const ScheduleView& schedule = view.schedule;
    set_checked(switch_, schedule.is_on);
    is_readable_ = schedule.is_readable;
    if (is_readable_) {
        for (std::size_t i = 0; i < days_.size(); ++i) {
            show_day(days_.at(i), schedule.days.at(i));
        }
    }
}

// As the original: the chosen day stays, but every list starts at its top.
void SchedulePage::opened() {
    for (lv_obj_t* day : days_) {
        lv_obj_scroll_to_y(day, 0, LV_ANIM_OFF);
    }
}

void SchedulePage::switch_tapped() {
    actions_.set_schedule_on(lv_obj_has_state(switch_, LV_STATE_CHECKED));
}

void SchedulePage::delete_tapped(const lv_obj_t* button) {
    const lv_obj_t* row = lv_obj_get_parent(button);
    const lv_obj_t* day = lv_obj_get_parent(row);
    if (is_readable_) {
        actions_.delete_schedule_point(static_cast<Weekday>(lv_obj_get_index(day)), lv_obj_get_index(row));
    }
}

void SchedulePage::open_form() {
    form_.open(static_cast<Weekday>(lv_tabview_get_tab_act(tabs_)));
}

}  // namespace ot3::screen
