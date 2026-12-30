#pragma once
#include <lvgl.h>

#include "ot3/screen/actions.h"
#include "ot3/screen/page.h"
#include "ot3/screen/pinned.h"
#include "ot3/screen/view.h"

namespace ot3::screen {

// Acts at once, without a question, and shows its message.
class ResetButton : private Pinned {
public:
    // `actions` and `navigator` must live as long as the button.
    ResetButton(lv_obj_t* column, const char* text, const char* message, ResetKind kind, Actions& actions,
                Navigator& navigator);

private:
    void tapped();

    Actions& actions_;
    Navigator& navigator_;
    ResetKind kind_;
    const char* message_;
};

// "Reset Settings" (specs/05d-screen-design.md, section 15).
class ResetPage final : public Page {
public:
    // All must live as long as the page.
    ResetPage(lv_obj_t* content, Actions& actions, Navigator& navigator);
    // EMPTY(on purpose): nothing on it changes.
    void refresh(const View& /*view*/) override {}

private:
    lv_obj_t* column_;
    ResetButton everything_;
    ResetButton wifi_;
    ResetButton settings_;
    ResetButton restart_;
};

}  // namespace ot3::screen
