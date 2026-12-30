#pragma once
#include <lvgl.h>

#include "ot3/screen/actions.h"
#include "ot3/screen/corrections.h"
#include "ot3/screen/dial.h"
#include "ot3/screen/page.h"
#include "ot3/screen/view.h"

namespace ot3::screen {

// Hot water (specs/05d-screen-design.md, section 8).
class WaterPage final : public Page, private Dial::TargetListener {
public:
    // Must live as long as `content`, to which the elements belong.
    WaterPage(lv_obj_t* content, Actions& actions, const Corrections& corrections);
    void refresh(const View& view) override;

private:
    void target_chosen(float target_c) override;
    void turn_on();
    void turn_off();

    Actions& actions_;
    Corrections corrections_;
    Dial dial_;
    lv_obj_t* on_;
    lv_obj_t* off_;
    bool is_on_ = false;
};

}  // namespace ot3::screen
