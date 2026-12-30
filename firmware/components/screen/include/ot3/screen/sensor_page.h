#pragma once
#include <lvgl.h>

#include <string_view>

#include "ot3/screen/actions.h"
#include "ot3/screen/corrections.h"
#include "ot3/screen/line_text.h"
#include "ot3/screen/page.h"
#include "ot3/screen/pinned.h"
#include "ot3/screen/scan_arrow.h"
#include "ot3/screen/view.h"

namespace ot3::screen {

// A picture with a caption. A tap chooses the source at once.
class SourceTile : private Pinned {
public:
    SourceTile(lv_obj_t* tiles, SensorSource source, const char* caption, const lv_img_dsc_t& icon, Actions& actions);
    void show_chosen(SensorSource chosen);

private:
    void tapped();

    Actions& actions_;
    SensorSource source_;
    lv_obj_t* tile_;
    lv_obj_t* icon_;
    lv_obj_t* caption_;
};

// Source of the room temperature, and the choice of the Bluetooth sensor (specs/05d-screen-design.md, section 9).
class SensorPage final : public Page {
public:
    // `content` and `actions` must live as long as the page.
    SensorPage(lv_obj_t* content, Actions& actions, const Corrections& corrections);
    void refresh(const View& view) override;
    void left() override;

private:
    [[nodiscard]] bool start_first_scan();
    void fill_list(const BluetoothView& bluetooth, bool with_found);
    void show_stored(std::string_view address);
    void arrow_tapped();
    void chosen();
    void store_choice();

    Actions& actions_;
    Corrections corrections_;
    lv_obj_t* panel_;
    lv_obj_t* tiles_;
    SourceTile built_in_;
    SourceTile external_;
    SourceTile mqtt_;
    SourceTile bluetooth_;
    lv_obj_t* bluetooth_row_;
    lv_obj_t* list_;
    ScanArrow arrow_;
    SensorSource source_ = SensorSource::BuiltIn;  // of the last refresh
    bool has_scanned_ = false;                     // since the start of the device, as the original
    LineText field_text_;                          // LVGL does not copy it
};

}  // namespace ot3::screen
