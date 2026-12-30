#pragma once
#include <lvgl.h>

#include "ot3/screen/corrections.h"
#include "ot3/screen/menu_tile.h"
#include "ot3/screen/page.h"
#include "ot3/screen/view.h"

namespace ot3::screen {

// First page of the menu: heating, hot water, sensor, schedule (specs/05d-screen-design.md, section 7).
class ClimateMenu final : public Page {
public:
    // Must live as long as `content`, to which the elements belong.
    ClimateMenu(lv_obj_t* content, Navigator& navigator, const Corrections& corrections);
    void refresh(const View& view) override;

private:
    Corrections corrections_;
    DialTile heating_;
    DialTile water_;
    IconTile sensor_;
    IconTile schedule_;
};

// Second page of the menu: WiFi, display, system info, reset.
class DeviceMenu final : public Page {
public:
    DeviceMenu(lv_obj_t* content, Navigator& navigator);
    void refresh(const View& view) override;

private:
    MenuTile wifi_;
    lv_obj_t* wifi_sign_;
    lv_obj_t* wifi_name_;
    IconTile display_;
    IconTile info_;
    IconTile reset_;
};

}  // namespace ot3::screen
