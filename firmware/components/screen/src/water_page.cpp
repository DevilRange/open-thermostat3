#include "ot3/screen/water_page.h"

#include <string_view>

#include "assets.h"
#include "climate.h"
#include "palette.h"
#include "texts.h"
#include "widgets.h"

namespace ot3::screen {
namespace {

constexpr lv_coord_t kPageY = 0;
constexpr Dial::Look kLook{
    .mode_row_width = 184,
    .mode_row_gap = 10,
    .status_color = palette::kWater,
    .target_color = palette::kWater,
};

// The words and the rule of the web page.
[[nodiscard]] std::string_view activity(const WaterView& water) {
    if (!water.is_on) {
        return texts::kWaterOff;
    }
    return water.is_heating ? texts::kWaterHeating : texts::kWaterIdle;
}

}  // namespace

WaterPage::WaterPage(lv_obj_t* content, Actions& actions, const Corrections& corrections)
    : Page(add_dial_page(content, kPageY)),
      actions_(actions),
      corrections_(corrections),
      dial_(container(), kLook, *this, corrections),
      on_(add_mode_button(dial_.mode_row(), ot3_icon_water)),
      off_(add_mode_button(dial_.mode_row(), ot3_icon_off)) {
    if (!corrections.water_activity_shown) {
        dial_.show_status(LineText().append(texts::kWaterHeating), palette::kWater);
    }
    on_event<&WaterPage::turn_on>(on_, LV_EVENT_CLICKED, this);
    on_event<&WaterPage::turn_off>(off_, LV_EVENT_CLICKED, this);
}

void WaterPage::refresh(const View& view) {
    const WaterView& water = view.water;
    is_on_ = water.is_on;
    set_checked(on_, is_on_);
    set_checked(off_, !is_on_);
    dial_.show_colors(water_ring_color(water), palette::kWater);
    dial_.show_temperature(water.temperature_c);
    if (corrections_.water_activity_shown) {
        dial_.show_status(LineText().append(activity(water)), palette::kWater);
    }
    // Only without the correction of B86, see HeatingPage::refresh().
    if (const auto rounded_c = dial_.show_target(water_scale(water), water.target_c)) {
        target_chosen(*rounded_c);
    }
}

void WaterPage::target_chosen(float target_c) {
    if (is_on_) {
        actions_.set_water_target(target_c);
    }
}

void WaterPage::turn_on() {
    actions_.set_water_on(true);
}
void WaterPage::turn_off() {
    actions_.set_water_on(false);
}

}  // namespace ot3::screen
