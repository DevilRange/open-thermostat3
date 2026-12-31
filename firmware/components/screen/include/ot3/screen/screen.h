#pragma once
#include <lvgl.h>

#include <memory>
#include <string_view>

#include "ot3/screen/actions.h"
#include "ot3/screen/bar.h"
#include "ot3/screen/corrections.h"
#include "ot3/screen/display_page.h"
#include "ot3/screen/heating_page.h"
#include "ot3/screen/info_page.h"
#include "ot3/screen/menu_pages.h"
#include "ot3/screen/page.h"
#include "ot3/screen/pinned.h"
#include "ot3/screen/reset_page.h"
#include "ot3/screen/schedule_page.h"
#include "ot3/screen/sensor_page.h"
#include "ot3/screen/view.h"
#include "ot3/screen/water_page.h"
#include "ot3/screen/wifi_page.h"

namespace ot3::screen {

// The whole touchscreen interface: a bar at the top and one page below it.
//
// Before: LVGL is started, a 480 x 480 display and a pointer are registered. In every pass the caller calls refresh(),
// then lv_tick_inc() and lv_timer_handler(), all from the same task. The PC program counts 40 ms per pass; the device
// passes the time that really went by, 50 to 70 ms. While the panel is dimmed the original does all this in every 7th
// pass only. The application has to do it in every pass as long as a finger is on the screen, otherwise the slider "Dim
// brightness" lags behind it (B133).
//
// Memory: this object owns the root element. LVGL's tree owns everything below it and frees it with the root; the
// pointers kept in the page classes only look. Pages are never deleted one by one, so such a pointer is valid as long
// as this object.
class Screen final : private Navigator, private Pinned {
public:
    // `actions` must live as long as this object.
    Screen(Actions& actions, const Corrections& corrections);

    void refresh(const View& view);
    // In every pass in which the display is dimmed or dark, after refresh() and before lv_timer_handler(). What was
    // asked on the bright display is forgotten.
    void light_is_low() { reset_.light_is_low(); }
    // Covers the whole screen, the bar too, with this text and "Restarting..." below it. It is drawn completely before
    // this returns, so the main loop may stand still afterwards: call it right before a long action that blocks, such
    // as an update. There is no way back, a restart has to follow. To be called from the task of refresh(), also from
    // within a function of Actions. The pages show their own messages. Letters: U+0020 to U+007E.
    void show_message(std::string_view text) const;
    // To be loaded with lv_scr_load(). Another screen must be loaded before this object is destroyed.
    [[nodiscard]] lv_obj_t* root() const { return root_.get(); }

private:
    struct DeleteElement {
        void operator()(lv_obj_t* element) const { lv_obj_del(element); }
    };

    void open(PageName page) override;
    void announce_restart(std::string_view message) override { show_message(message); }
    [[nodiscard]] Page& find(PageName page);
    void leave_page();
    void open_menu() { open(PageName::MenuClimate); }
    void open_second_menu() { open(PageName::MenuDevice); }

    std::unique_ptr<lv_obj_t, DeleteElement> root_;
    Bar bar_;
    lv_obj_t* content_;
    // In the order of the original: later ones lie above earlier ones.
    HeatingPage heating_;
    WaterPage water_;
    SensorPage sensor_;
    SchedulePage schedule_;
    WifiPage wifi_;
    DisplayPage display_;
    InfoPage info_;
    ResetPage reset_;
    ClimateMenu climate_menu_;
    DeviceMenu device_menu_;
    lv_obj_t* menu_button_;
    lv_obj_t* previous_;
    lv_obj_t* next_;
    PageName shown_ = PageName::Heating;
};

}  // namespace ot3::screen
