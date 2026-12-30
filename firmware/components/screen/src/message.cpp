#include "message.h"

#include "assets.h"
#include "ot3/screen/line_text.h"
#include "palette.h"
#include "panel_page.h"
#include "texts.h"
#include "widgets.h"

namespace ot3::screen {
namespace {

constexpr lv_coord_t kFull = LV_PCT(100);
constexpr lv_coord_t kTextY = 200;
constexpr lv_coord_t kRestartingY = 226;

void add_line(lv_obj_t* cover, std::string_view text, lv_coord_t y) {
    lv_obj_t* label = add_label(cover, fonts::kMessage, palette::kMessage);
    set_text(label, LineText().append(text));
    lv_obj_align(label, LV_ALIGN_TOP_MID, 0, y);
}

}  // namespace

void draw_message(lv_obj_t* root, std::string_view text) {
    lv_obj_t* cover = add_box(root, kFull, kFull);
    lv_obj_add_flag(cover, LV_OBJ_FLAG_FLOATING);   // not below the bar and the page, but over them
    lv_obj_add_flag(cover, LV_OBJ_FLAG_CLICKABLE);  // so that a touch reaches nothing below
    lv_obj_set_style_bg_color(cover, lv_color_hex(palette::kBackground), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(cover, LV_OPA_COVER, LV_PART_MAIN);
    add_line(cover, text, kTextY);
    add_line(cover, texts::kRestarting, kRestartingY);
    lv_refr_now(lv_obj_get_disp(root));
}

}  // namespace ot3::screen
