#pragma once
#include <lvgl.h>

#include <cstdint>

#include "ot3/screen/actions.h"
#include "ot3/screen/page.h"
#include "ot3/screen/pinned.h"
#include "ot3/screen/view.h"

namespace ot3::screen {

// Stores one of the four values of the page.
using StoreByte = void (Actions::*)(std::uint8_t value);

// A caption and below it a slider from 0 to 255 with its number at the right.
class BrightnessSlider : private Pinned {
public:
    BrightnessSlider(lv_obj_t* panel, const char* caption, Actions& actions, StoreByte store);

    [[nodiscard]] lv_obj_t* element() const { return slider_; }
    // While the slider is touched it keeps its value, and stores it again if `value` is another one.
    void show(std::uint8_t value);

private:
    void moved();

    Actions& actions_;
    StoreByte store_;
    lv_obj_t* slider_;
    lv_obj_t* number_;
};

// A caption, "-", three digits for 0 to 255 seconds, "+". A tap on a digit makes it the one that "-" and "+" change; at
// first it is the last one.
class SecondsBox : private Pinned {
public:
    // `lines`: placement of the line inside of the box. It cannot be seen; the original has two different ones.
    SecondsBox(lv_obj_t* panel, const char* caption, lv_flex_align_t lines, Actions& actions, StoreByte store);
    void show(std::uint8_t seconds);

private:
    void step_down();
    void step_up();
    void store_change(std::int32_t before);

    Actions& actions_;
    StoreByte store_;
    lv_obj_t* box_;
    lv_obj_t* minus_;
    lv_obj_t* digits_;
    lv_obj_t* plus_;
};

// Brightness and times of the screen (specs/05d-screen-design.md, section 13).
class DisplayPage final : public Page {
public:
    // `content` and `actions` must live as long as the page.
    DisplayPage(lv_obj_t* content, Actions& actions);
    void refresh(const View& view) override;

private:
    void dimmed_touched() { actions_.preview_dimmed_brightness(true); }
    void dimmed_released() { actions_.preview_dimmed_brightness(false); }

    Actions& actions_;
    lv_obj_t* panel_;
    BrightnessSlider active_;
    BrightnessSlider dimmed_;
    SecondsBox dim_time_;
    SecondsBox off_time_;
};

}  // namespace ot3::screen
