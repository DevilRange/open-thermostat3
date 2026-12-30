#pragma once
#include <lvgl.h>

namespace ot3::screen {

// The round arrow beside a list of what was found nearby: a tap searches again, and it turns while the search runs.
class ScanArrow {
public:
    explicit ScanArrow(lv_obj_t* row);

    // Takes the taps.
    [[nodiscard]] lv_obj_t* element() const { return arrow_; }
    void show_scanning(bool is_scanning);

private:
    lv_obj_t* arrow_;
    bool is_turning_ = false;
};

}  // namespace ot3::screen
