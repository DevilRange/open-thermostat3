#include "ot3/screen/scan_arrow.h"

#include <cstdint>

#include "assets.h"
#include "palette.h"
#include "panel_page.h"

namespace ot3::screen {
namespace {

constexpr lv_coord_t kSize = 48;
constexpr std::int32_t kFullTurn = 3600;  // in 1/10 degree
constexpr std::uint32_t kTurnMs = 2000;

void set_angle(void* arrow, std::int32_t angle) {
    lv_img_set_angle(static_cast<lv_obj_t*>(arrow), static_cast<std::int16_t>(angle));
}

[[nodiscard]] lv_obj_t* add_arrow(lv_obj_t* row) {
    lv_obj_t* arrow = lv_img_create(add_box(row, kSize, kSize));
    lv_img_set_src(arrow, &ot3_icon_refresh);
    lv_obj_center(arrow);
    lv_obj_add_flag(arrow, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(arrow, LV_OBJ_FLAG_SCROLLABLE);
    style_plain_icon(arrow, palette::kBackground);
    return arrow;
}

}  // namespace

ScanArrow::ScanArrow(lv_obj_t* row) : arrow_(add_arrow(row)) {}

void ScanArrow::show_scanning(bool is_scanning) {
    if (is_scanning == is_turning_) {
        return;
    }
    is_turning_ = is_scanning;
    if (!is_scanning) {
        lv_anim_del(arrow_, set_angle);
        set_angle(arrow_, 0);
        return;
    }
    // LVGL copies this and drops it together with the arrow.
    lv_anim_t turn;
    lv_anim_init(&turn);
    lv_anim_set_var(&turn, arrow_);
    lv_anim_set_exec_cb(&turn, set_angle);
    lv_anim_set_values(&turn, 0, kFullTurn);
    lv_anim_set_time(&turn, kTurnMs);
    lv_anim_set_repeat_count(&turn, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&turn);
}

}  // namespace ot3::screen
