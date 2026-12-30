#pragma once
#include <lvgl.h>

#include <cstdint>
#include <optional>

#include "ot3/screen/corrections.h"
#include "ot3/screen/line_text.h"
#include "ot3/screen/pinned.h"
#include "ot3/screen/target_scale.h"

namespace ot3::screen {

// A ring to turn, "-" and "+", a row for mode buttons, a large temperature, a status line and the target.
//
// It keeps two things apart (05d, defect S1 = B86): show_target() only shows; only a touch calls
// TargetListener::target_chosen().
class Dial : private Pinned {
public:
    class TargetListener {
    public:
        // The user turned the ring or touched "-" or "+". The value is within the limits.
        virtual void target_chosen(float target_c) = 0;

    protected:
        TargetListener() = default;
        TargetListener(const TargetListener&) = default;
        TargetListener(TargetListener&&) = default;
        TargetListener& operator=(const TargetListener&) = default;
        TargetListener& operator=(TargetListener&&) = default;
        ~TargetListener() = default;
    };

    // What differs between the pages, besides the values.
    struct Look {
        lv_coord_t mode_row_width;
        lv_coord_t mode_row_gap;
        std::uint32_t status_color;
        std::uint32_t target_color;
    };

    // Both must live as long as the page.
    Dial(lv_obj_t* page, const Look& look, TargetListener& listener, const Corrections& corrections);

    [[nodiscard]] lv_obj_t* mode_row() const { return mode_row_; }

    void show_temperature(float value_c);
    void show_status(const LineText& text, std::uint32_t color);
    // A small line above the status. Its element exists only after the first text, so a dial that never had one is the
    // original's.
    void show_pause_reason(const LineText& text);
    void show_colors(std::uint32_t ring, std::uint32_t target);
    // Shows the target: the ring at the value itself, limited to the range, the text as it is. While the ring is
    // touched nothing is shown.
    // Without the correction of B86 the text is rounded to the step, and a value is returned that the original stores
    // at this moment (05d, S1): the shown one, if it differs from the target and is within the limits.
    [[nodiscard]] std::optional<float> show_target(const TargetScale& scale, float target_c);

private:
    void add_ring(lv_obj_t* page);
    void add_mode_row(const Look& look);
    void add_step_row();
    void add_texts(const Look& look);
    void set_ring_range();
    [[nodiscard]] std::optional<float> show_target_rounded(float target_c, bool has_moved);
    float show_rounded(float value_c);
    void show_target_text(float value_c);
    void ring_turned();
    void step_pressed() { has_repeated_ = false; }
    void minus_tapped();
    void plus_tapped();
    void minus_repeated();
    void plus_repeated();
    void step(float change_c);
    [[nodiscard]] bool is_allowed(float target_c) const;
    void choose(float target_c);

    TargetListener& listener_;
    Corrections corrections_;
    TargetScale scale_;
    float target_c_ = 0.0F;      // limited to the range
    bool has_repeated_ = false;  // since "-" or "+" was pressed
    lv_obj_t* ring_ = nullptr;
    lv_obj_t* mode_row_ = nullptr;
    lv_obj_t* temperature_ = nullptr;
    lv_obj_t* status_ = nullptr;
    lv_obj_t* pause_reason_ = nullptr;
    lv_obj_t* target_ = nullptr;
};

}  // namespace ot3::screen
