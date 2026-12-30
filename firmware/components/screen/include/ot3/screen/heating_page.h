#pragma once
#include <lvgl.h>

#include "ot3/screen/actions.h"
#include "ot3/screen/corrections.h"
#include "ot3/screen/dial.h"
#include "ot3/screen/page.h"
#include "ot3/screen/pinned.h"
#include "ot3/screen/view.h"

namespace ot3::screen {

// A button that is lit while its mode is active and stores the mode when tapped.
class ModeButton : private Pinned {
public:
    ModeButton(lv_obj_t* row, const lv_img_dsc_t& icon, HeatingMode mode, Actions& actions);
    void show_active(HeatingMode active);
    void set_offered(bool offered);

private:
    void tapped();

    Actions& actions_;
    HeatingMode mode_;
    lv_obj_t* button_;
};

// The start page (specs/05d-screen-design.md, section 6).
class HeatingPage final : public Page, private Dial::TargetListener {
public:
    // Must live as long as `content`, to which the elements belong.
    HeatingPage(lv_obj_t* content, Actions& actions, const Corrections& corrections);
    void refresh(const View& view) override;

private:
    void show_status(const View& view);
    void target_chosen(float target_c) override;
    void store_target(float target_c);

    Actions& actions_;
    Dial dial_;
    ModeButton heat_;
    ModeButton cool_;
    ModeButton manual_;
    ModeButton off_;
    HeatingMode mode_ = HeatingMode::Off;
};

}  // namespace ot3::screen
