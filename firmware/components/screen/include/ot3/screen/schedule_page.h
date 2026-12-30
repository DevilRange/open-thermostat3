#pragma once
#include <lvgl.h>

#include <array>
#include <span>

#include "ot3/screen/actions.h"
#include "ot3/screen/corrections.h"
#include "ot3/screen/page.h"
#include "ot3/screen/schedule_form.h"
#include "ot3/screen/view.h"

namespace ot3::screen {

// The points of the week, one tab per day (specs/05d-screen-design.md, sections 10 and 11).
class SchedulePage final : public Page {
public:
    // `content` and `actions` must live as long as the page.
    SchedulePage(lv_obj_t* content, Actions& actions, const Corrections& corrections);
    void refresh(const View& view) override;
    void opened() override;
    // The form is left by its own buttons only.
    [[nodiscard]] bool hides_menu_button() const override { return form_.is_open(); }

private:
    void add_row(lv_obj_t* day, const SchedulePoint& point);
    void show_day(lv_obj_t* day, std::span<const SchedulePoint> points);
    void switch_tapped();
    void delete_tapped(const lv_obj_t* button);
    void open_form();

    Actions& actions_;
    Corrections corrections_;
    lv_obj_t* panel_;
    lv_obj_t* switch_;
    lv_obj_t* tabs_;
    std::array<lv_obj_t*, kDaysPerWeek> days_;
    lv_obj_t* add_;
    ScheduleForm form_;
    bool is_readable_ = false;  // at the last refresh
};

}  // namespace ot3::screen
