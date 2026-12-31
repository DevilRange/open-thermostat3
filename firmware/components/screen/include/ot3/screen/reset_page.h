#pragma once
#include <lvgl.h>

#include <cstdint>

#include "ot3/screen/actions.h"
#include "ot3/screen/corrections.h"
#include "ot3/screen/page.h"
#include "ot3/screen/pinned.h"
#include "ot3/screen/view.h"

namespace ot3::screen {

// The question that stands in place of the text of a button that erases. At most one button of the page asks.
class ResetQuestion {
public:
    // From now on this is the question. It must live as long as this object, like the texts of ask().
    void set_words(const char* words) { words_ = words; }
    // `label` must live as long as the question is asked.
    void ask(lv_obj_t* label, const char* text);
    // The button has its own text again.
    void withdraw();
    void withdraw_if_old();
    [[nodiscard]] bool is_on(const lv_obj_t* label) const { return label_ == label; }
    // Whether this touch can be an answer. One that begins right after the question is the first one bouncing.
    [[nodiscard]] bool could_be_read_before(std::uint32_t touched_ms) const;

private:
    const char* words_ = "";
    lv_obj_t* label_ = nullptr;
    const char* text_ = nullptr;
    std::uint32_t asked_ms_ = 0;
};

// What a button of the reset page is for.
struct ResetChoice {
    const char* text;
    const char* message;
    ResetKind kind;
    bool asks_first;
};

// Acts and shows its message, at the first tap or, if it asks first, at the second one.
class ResetButton : private Pinned {
public:
    // `question`, `actions` and `navigator` must live as long as the button.
    ResetButton(lv_obj_t* column, const ResetChoice& choice, ResetQuestion& question, Actions& actions,
                Navigator& navigator);

private:
    void touched() { touched_ms_ = lv_tick_get(); }
    void tapped();
    [[nodiscard]] bool may_act();

    ResetChoice choice_;
    ResetQuestion& question_;
    Actions& actions_;
    Navigator& navigator_;
    lv_obj_t* label_;
    std::uint32_t touched_ms_ = 0;
};

// "Reset Settings" (specs/05d-screen-design.md, section 15). The questions belong here and not to Actions, because the
// web page, which asks by itself, uses the same action.
class ResetPage final : public Page {
public:
    // `content`, `actions` and `navigator` must live as long as the page.
    ResetPage(lv_obj_t* content, Actions& actions, Navigator& navigator, const Corrections& corrections);
    void refresh(const View& view) override;
    void left() override { question_.withdraw(); }
    void light_is_low() { question_.withdraw(); }

private:
    lv_obj_t* column_;
    ResetQuestion question_;
    ResetButton everything_;
    ResetButton wifi_;
    ResetButton settings_;
    ResetButton restart_;
};

}  // namespace ot3::screen
