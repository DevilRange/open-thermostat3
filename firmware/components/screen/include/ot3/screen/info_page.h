#pragma once
#include <lvgl.h>

#include "ot3/screen/actions.h"
#include "ot3/screen/corrections.h"
#include "ot3/screen/page.h"
#include "ot3/screen/view.h"

namespace ot3::screen {

// "System Info" (specs/05d-screen-design.md, section 14).
class InfoPage final : public Page {
public:
    // `content` and `actions` must live as long as the page.
    InfoPage(lv_obj_t* content, Actions& actions, const Corrections& corrections);
    void refresh(const View& view) override;

private:
    void sleep_tapped();

    Actions& actions_;
    Corrections corrections_;
    lv_obj_t* panel_;
    lv_obj_t* lines_;
    lv_obj_t* sleep_;
};

}  // namespace ot3::screen
