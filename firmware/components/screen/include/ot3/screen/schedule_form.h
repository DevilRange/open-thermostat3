#pragma once
#include <lvgl.h>

#include <array>

#include "ot3/screen/actions.h"
#include "ot3/screen/pinned.h"
#include "ot3/screen/view.h"

namespace ot3::screen {

// "Add set point": covers the schedule page while it is open. It keeps temperature and time from one use to the next.
class ScheduleForm : private Pinned {
public:
    // Both must live as long as the page.
    ScheduleForm(lv_obj_t* panel, Actions& actions);

    // With only this day ticked. "Add" closes it, unless there is no room for the point: then it says so.
    void open(Weekday day);
    [[nodiscard]] bool is_open() const { return !lv_obj_has_flag(form_, LV_OBJ_FLAG_HIDDEN); }

private:
    void ring_turned();
    void add_tapped();
    void close();

    Actions& actions_;
    lv_obj_t* form_;
    lv_obj_t* page_;
    std::array<lv_obj_t*, kDaysPerWeek> days_;
    lv_obj_t* values_;
    lv_obj_t* ring_;
    lv_obj_t* temperature_;
    lv_obj_t* hour_;
    lv_obj_t* minute_;
};

}  // namespace ot3::screen
