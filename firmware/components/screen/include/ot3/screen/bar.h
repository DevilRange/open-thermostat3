#pragma once
#include <lvgl.h>

#include "ot3/screen/view.h"

namespace ot3::screen {

// The bar at the top of every page: address on the left, three icons on the right (specs/05d-screen-design.md, section
// 5).
class Bar {
public:
    explicit Bar(lv_obj_t* root);
    void refresh(const View& view);

private:
    void add_address(lv_obj_t* bar);
    void add_icons(lv_obj_t* bar);

    lv_obj_t* address_ = nullptr;
    lv_obj_t* wifi_ = nullptr;
    lv_obj_t* bluetooth_ = nullptr;
    lv_obj_t* opentherm_ = nullptr;
};

}  // namespace ot3::screen
