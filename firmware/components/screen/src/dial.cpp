#include "ot3/screen/dial.h"

#include <cmath>

#include "assets.h"
#include "ot3/screen/line_text.h"
#include "palette.h"
#include "texts.h"
#include "widgets.h"

namespace ot3::screen {
namespace {

// Sizes and distances from the centre of the ring: specs/05d-screen-design.md, sections 6 and 8.
constexpr lv_coord_t kRingWidth = 400;
constexpr lv_coord_t kRingThickness = 24;
constexpr lv_coord_t kModeRowHeight = 48;
constexpr lv_coord_t kModeRowY = 132;
constexpr lv_coord_t kStepRowWidth = 132;
constexpr lv_coord_t kStepRowHeight = 54;
constexpr lv_coord_t kStepRowY = 185;
constexpr Padding kStepRowPadding{.top = 4, .right = 4, .bottom = 4, .left = 4};
constexpr lv_coord_t kStepButtonSize = 48;
constexpr lv_coord_t kTemperatureY = -27;
constexpr lv_coord_t kStatusY = -90;
constexpr lv_coord_t kPauseReasonY = -112;
constexpr lv_coord_t kLongestStatus = 400;
constexpr lv_coord_t kTargetY = 47;

constexpr lv_coord_t kFullHeight = LV_PCT(100);

// The screen counts in 1/100 °C.
constexpr float kSameTargetC = 0.005F;

// The sign takes the pressed colour together with its button.
void press_sign(lv_event_t* event) {
    lv_obj_add_state(lv_obj_get_child(lv_event_get_target(event), 0), LV_STATE_PRESSED);
}
void release_sign(lv_event_t* event) {
    lv_obj_clear_state(lv_obj_get_child(lv_event_get_target(event), 0), LV_STATE_PRESSED);
}

[[nodiscard]] lv_obj_t* add_step_button(lv_obj_t* row, const char* sign) {
    lv_obj_t* button = lv_btn_create(row);
    lv_obj_set_size(button, kStepButtonSize, kStepButtonSize);
    lv_obj_set_style_radius(button, kStepButtonSize, LV_PART_MAIN);
    lv_obj_set_style_bg_color(button, lv_color_hex(palette::kBackground), LV_PART_MAIN);
    lv_obj_set_style_border_color(button, lv_color_hex(palette::kStepButton), LV_PART_MAIN);
    lv_obj_set_style_border_width(button, 1, LV_PART_MAIN);
    lv_obj_set_style_bg_color(button, lv_color_hex(palette::kPressed), kPressedMain);
    lv_obj_set_style_border_color(button, lv_color_hex(palette::kStepButtonPressed), kPressedMain);

    lv_obj_t* label = add_label(button, fonts::kStepSign, palette::kStepButton);
    lv_label_set_text_static(label, sign);
    lv_obj_center(label);
    lv_obj_set_style_text_color(label, lv_color_hex(palette::kStepButtonPressed), kPressedMain);
    lv_obj_add_event_cb(button, press_sign, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(button, release_sign, LV_EVENT_RELEASED, nullptr);
    lv_obj_add_event_cb(button, release_sign, LV_EVENT_PRESS_LOST, nullptr);
    return button;
}

}  // namespace

Dial::Dial(lv_obj_t* page, const Look& look, TargetListener& listener, const Corrections& corrections)
    : listener_(listener), corrections_(corrections) {
    add_ring(page);
    add_mode_row(look);
    add_step_row();
    add_texts(look);
}

void Dial::add_ring(lv_obj_t* page) {
    ring_ = lv_arc_create(page);
    lv_obj_set_size(ring_, kRingWidth, kFullHeight);
    lv_obj_center(ring_);
    lv_obj_set_style_arc_width(ring_, kRingThickness, LV_PART_MAIN);
    lv_obj_set_style_arc_width(ring_, kRingThickness, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(ring_, lv_color_hex(palette::kPressed), LV_PART_MAIN);
    lv_obj_set_style_bg_color(ring_, lv_color_hex(palette::kKnob), LV_PART_KNOB);
    lv_arc_set_value(ring_, 0);  // LVGL draws a ring without a value half full
    on_event<&Dial::ring_turned>(ring_, LV_EVENT_VALUE_CHANGED, this);
}

void Dial::add_mode_row(const Look& look) {
    mode_row_ = add_container(ring_, look.mode_row_width, kModeRowHeight);
    lv_obj_align(mode_row_, LV_ALIGN_CENTER, 0, kModeRowY);
    set_row(mode_row_, {.main = LV_FLEX_ALIGN_CENTER, .cross = LV_FLEX_ALIGN_START, .lines = LV_FLEX_ALIGN_CENTER});
    set_gap(mode_row_, 0, look.mode_row_gap);
}

void Dial::add_step_row() {
    lv_obj_t* row = add_container(ring_, kStepRowWidth, kStepRowHeight);
    lv_obj_align(row, LV_ALIGN_CENTER, 0, kStepRowY);
    set_padding(row, kStepRowPadding);
    set_row(row, {.main = LV_FLEX_ALIGN_SPACE_BETWEEN, .cross = LV_FLEX_ALIGN_START, .lines = LV_FLEX_ALIGN_START});

    // A tap acts on release. A long press repeats, and LVGL reports its release as a tap, too (05d, 4).
    lv_obj_t* minus = add_step_button(row, texts::kMinus);
    on_event<&Dial::step_pressed>(minus, LV_EVENT_PRESSED, this);
    on_event<&Dial::minus_tapped>(minus, LV_EVENT_CLICKED, this);
    on_event<&Dial::minus_repeated>(minus, LV_EVENT_LONG_PRESSED_REPEAT, this);
    lv_obj_t* plus = add_step_button(row, texts::kPlus);
    on_event<&Dial::step_pressed>(plus, LV_EVENT_PRESSED, this);
    on_event<&Dial::plus_tapped>(plus, LV_EVENT_CLICKED, this);
    on_event<&Dial::plus_repeated>(plus, LV_EVENT_LONG_PRESSED_REPEAT, this);
}

void Dial::add_texts(const Look& look) {
    temperature_ = lv_label_create(ring_);
    lv_obj_set_style_text_font(temperature_, &fonts::kLargeDigits, LV_PART_MAIN);
    lv_label_set_text_static(temperature_, texts::kNumberAtStart);
    lv_obj_align(temperature_, LV_ALIGN_CENTER, 0, kTemperatureY);
    status_ = add_label(ring_, fonts::kStatus, look.status_color);
    lv_label_set_text_static(status_, "");
    lv_obj_align(status_, LV_ALIGN_CENTER, 0, kStatusY);
    target_ = add_label(ring_, fonts::kTarget, look.target_color);
    lv_label_set_text_static(target_, texts::kNumberAtStart);
    lv_obj_align(target_, LV_ALIGN_CENTER, 0, kTargetY);
}

void Dial::show_temperature(float value_c) {
    set_text(temperature_, measured_text(value_c, corrections_.unknown_as_dashes));
}

void Dial::show_status(const LineText& text, std::uint32_t color) {
    if (set_text(status_, text) && corrections_.long_status_scrolls) {
        limit_width(status_, kLongestStatus);
    }
    set_text_color(status_, color);
}

void Dial::show_pause_reason(const LineText& text) {
    const bool has_text = !text.view().empty();
    if (pause_reason_ == nullptr) {
        if (!has_text) {
            return;
        }
        pause_reason_ = add_label(ring_, fonts::kPauseReason, palette::kPauseReason);
        lv_obj_align(pause_reason_, LV_ALIGN_CENTER, 0, kPauseReasonY);
    }
    set_text(pause_reason_, text);
    set_visible(pause_reason_, has_text);
}

void Dial::show_colors(std::uint32_t ring, std::uint32_t target) {
    set_arc_color(ring_, LV_PART_INDICATOR, ring);
    set_text_color(target_, target);
}

std::optional<float> Dial::show_target(const TargetScale& scale, float target_c) {
    scale_ = scale;
    target_c_ = limited(scale, target_c);
    set_ring_range();
    // While the finger is on the ring, the ring leads. A target that arrives meanwhile is shown after the release.
    if (lv_obj_has_state(ring_, LV_STATE_PRESSED)) {
        return std::nullopt;
    }
    const std::int16_t units = to_ring(scale, target_c_);
    const bool has_moved = lv_arc_get_value(ring_) != units;
    lv_arc_set_value(ring_, units);
    if (corrections_.foreign_target_kept) {
        show_target_text(std::isnan(target_c) ? target_c_ : target_c);
        return std::nullopt;
    }
    return show_target_rounded(target_c, has_moved);
}

// The original writes the text only when the ring moves; that is why a target at the lowest value is missing after a
// start (B88; 05d, S2). For a target outside of the limits the ring always counts as moved.
std::optional<float> Dial::show_target_rounded(float target_c, bool has_moved) {
    if (!has_moved && target_c == target_c_) {
        if (corrections_.lowest_target_shown) {
            show_rounded(target_c_);
        }
        return std::nullopt;
    }
    const float shown_c = show_rounded(target_c_);
    const bool is_same = std::fabs(shown_c - target_c) < kSameTargetC;
    return is_same || !is_allowed(shown_c) ? std::nullopt : std::optional(shown_c);
}

// If the lowest value is also the highest one, LVGL would divide by zero as soon as a finger moves on the ring. Then
// the ring takes no touch, and its range gets one more unit for a finger that is already there. The unit is below, so
// that the ring is full, or above with crossed limits, so that it is empty: both as in the original.
void Dial::set_ring_range() {
    std::int16_t highest = to_ring(scale_, scale_.max_c);
    std::int16_t lowest = to_ring(scale_, scale_.min_c);
    set_clickable(ring_, lowest < highest);
    if (lowest == highest) {
        --lowest;
    } else if (lowest > highest) {
        highest = static_cast<std::int16_t>(lowest + 1);
    }
    lv_arc_set_range(ring_, lowest, highest);
}

// The rounded value can lie above the highest one: 55 with a step of 2 gives 56. As in the original it is shown, but
// not stored.
float Dial::show_rounded(float value_c) {
    const float shown_c = rounded(scale_, value_c);
    show_target_text(shown_c);
    return shown_c;
}

void Dial::show_target_text(float value_c) {
    set_text(target_, temperature_text(value_c, target_decimals(scale_)));
}

void Dial::ring_turned() {
    choose(show_rounded(from_ring(scale_, lv_arc_get_value(ring_))));
}

void Dial::minus_tapped() {
    if (!has_repeated_ || !corrections_.no_step_after_repeat) {
        step(-scale_.button_step_c);
    }
}
void Dial::plus_tapped() {
    if (!has_repeated_ || !corrections_.no_step_after_repeat) {
        step(scale_.button_step_c);
    }
}
void Dial::minus_repeated() {
    has_repeated_ = true;
    step(-scale_.button_step_c);
}
void Dial::plus_repeated() {
    has_repeated_ = true;
    step(scale_.button_step_c);
}

// The original stores the sum and rounds it in the next refresh, unless that leads out of the limits. With B86
// corrected nothing is rounded later, so it happens here, with the same result.
void Dial::step(float change_c) {
    const float sum_c = target_c_ + change_c;
    const float rounded_c = rounded(scale_, sum_c);
    choose(corrections_.foreign_target_kept && is_allowed(sum_c) && is_allowed(rounded_c) ? rounded_c : sum_c);
}

bool Dial::is_allowed(float target_c) const {
    const std::int16_t units = to_ring(scale_, target_c);
    return units >= to_ring(scale_, scale_.min_c) && units <= to_ring(scale_, scale_.max_c);
}

void Dial::choose(float target_c) {
    if (is_allowed(target_c)) {
        listener_.target_chosen(target_c);
    }
}

}  // namespace ot3::screen
