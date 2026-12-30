#include "ot3/screen/info_page.h"

#include "assets.h"
#include "ot3/screen/system_info.h"
#include "palette.h"
#include "panel_page.h"
#include "texts.h"
#include "widgets.h"

namespace ot3::screen {
namespace {

constexpr lv_coord_t kFullWidth = LV_PCT(100);
constexpr Padding kPanelPadding{.top = 8, .right = 16, .bottom = 16, .left = 16};
constexpr lv_coord_t kLinesHeight = 300;
constexpr lv_coord_t kLineSpace = 4;
constexpr lv_coord_t kSleepGap = 10;

[[nodiscard]] lv_obj_t* add_lines(lv_obj_t* panel) {
    lv_obj_t* lines = add_label(panel, fonts::kTitle, palette::kPanelText);
    lv_obj_set_size(lines, kFullWidth, kLinesHeight);
    lv_obj_set_style_text_line_space(lines, kLineSpace, LV_PART_MAIN);
    return lines;
}

[[nodiscard]] lv_obj_t* add_sleep_switch(lv_obj_t* panel) {
    lv_obj_t* row = add_box(panel, kFullWidth, LV_SIZE_CONTENT);
    set_row(row, {.main = LV_FLEX_ALIGN_START, .cross = LV_FLEX_ALIGN_CENTER, .lines = LV_FLEX_ALIGN_CENTER});
    set_gap(row, 0, kSleepGap);
    lv_obj_t* on_off = add_switch(row);
    lv_label_set_text_static(lv_label_create(row), texts::kSleepMode);
    return on_off;
}

}  // namespace

InfoPage::InfoPage(lv_obj_t* content, Actions& actions, const Corrections& corrections)
    : Page(add_panel_page(content)),
      actions_(actions),
      corrections_(corrections),
      panel_(
          add_panel(container(), texts::kInfoTitle, kPanelPadding,
                    {.main = LV_FLEX_ALIGN_START, .cross = LV_FLEX_ALIGN_START, .lines = LV_FLEX_ALIGN_SPACE_BETWEEN})),
      lines_(add_lines(panel_)),
      sleep_(add_sleep_switch(panel_)) {
    on_event<&InfoPage::sleep_tapped>(sleep_, LV_EVENT_VALUE_CHANGED, this);
}

void InfoPage::refresh(const View& view) {
    set_text(lines_, system_info(view, corrections_));
    set_checked(sleep_, view.system.may_sleep);
}

void InfoPage::sleep_tapped() {
    actions_.set_sleep_allowed(lv_obj_has_state(sleep_, LV_STATE_CHECKED));
}

}  // namespace ot3::screen
