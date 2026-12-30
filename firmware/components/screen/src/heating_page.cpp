#include "ot3/screen/heating_page.h"

#include "assets.h"
#include "climate.h"
#include "ot3/screen/status_line.h"
#include "palette.h"
#include "widgets.h"

namespace ot3::screen {
namespace {

constexpr lv_coord_t kPageY = 2;
constexpr Dial::Look kLook{
    .mode_row_width = 252,
    .mode_row_gap = 20,
    .status_color = palette::kStatus,
    .target_color = palette::kHeatTarget,
};

}  // namespace

ModeButton::ModeButton(lv_obj_t* row, const lv_img_dsc_t& icon, HeatingMode mode, Actions& actions)
    : actions_(actions), mode_(mode), button_(add_mode_button(row, icon)) {
    on_event<&ModeButton::tapped>(button_, LV_EVENT_CLICKED, this);
}

void ModeButton::show_active(HeatingMode active) {
    set_checked(button_, active == mode_);
}
void ModeButton::set_offered(bool offered) {
    set_visible(button_, offered);
}
void ModeButton::tapped() {
    actions_.set_heating_mode(mode_);
}

HeatingPage::HeatingPage(lv_obj_t* content, Actions& actions, const Corrections& corrections)
    : Page(add_dial_page(content, kPageY)),
      actions_(actions),
      dial_(container(), kLook, *this, corrections),
      heat_(dial_.mode_row(), ot3_icon_heat, HeatingMode::Heat, actions),
      cool_(dial_.mode_row(), ot3_icon_cool, HeatingMode::Cool, actions),
      manual_(dial_.mode_row(), ot3_icon_manual, HeatingMode::Manual, actions),
      off_(dial_.mode_row(), ot3_icon_off, HeatingMode::Off, actions) {}

void HeatingPage::refresh(const View& view) {
    const HeatingView& heating = view.heating;
    mode_ = heating.mode;

    heat_.show_active(mode_);
    cool_.show_active(mode_);
    manual_.show_active(mode_);
    off_.show_active(mode_);
    cool_.set_offered(view.boiler.can_cool || mode_ == HeatingMode::Cool);
    const HeatingColors colors = heating_colors(mode_);
    dial_.show_colors(colors.ring, colors.target);
    dial_.show_temperature(heating_temperature(heating));
    show_status(view);

    // Only without the correction of B86 is there a value: the original stores what it shows, rounded and limited.
    if (const auto rounded_c = dial_.show_target(heating_scale(heating), heating_target(heating))) {
        store_target(*rounded_c);
    }
}

void HeatingPage::show_status(const View& view) {
    bool is_pause = false;
    {  // the first text leaves the stack before the second one comes
        const StatusLine status = heating_status(view);
        dial_.show_status(status.text, status.is_error ? palette::kError : palette::kStatus);
        is_pause = status.is_pause;
    }
    dial_.show_pause_reason(is_pause ? pause_reason(view.pause) : LineText());
}

void HeatingPage::target_chosen(float target_c) {
    store_target(target_c);
}

void HeatingPage::store_target(float target_c) {
    if (mode_ == HeatingMode::Manual) {
        actions_.set_flow_target(target_c);
    } else if (mode_ != HeatingMode::Off) {
        actions_.set_room_target(target_c);
    }
}

}  // namespace ot3::screen
