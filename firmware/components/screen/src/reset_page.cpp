#include "ot3/screen/reset_page.h"

#include "palette.h"
#include "panel_page.h"
#include "texts.h"
#include "widgets.h"

namespace ot3::screen {
namespace {

constexpr lv_coord_t kFullWidth = LV_PCT(100);
constexpr Padding kPadding{.top = 8, .right = 8, .bottom = 8, .left = 8};
constexpr lv_coord_t kButtonGap = 16;
constexpr lv_coord_t kButtonHeight = 50;
constexpr std::uint32_t kAnswerWithinMs = 5'000;
constexpr std::uint32_t kReadingMs = 500;  // from the question to the touch that answers it
constexpr FlexPlacement kAtStart{
    .main = LV_FLEX_ALIGN_START,
    .cross = LV_FLEX_ALIGN_START,
    .lines = LV_FLEX_ALIGN_START,
};

[[nodiscard]] lv_obj_t* add_column(lv_obj_t* page) {
    lv_obj_t* column = add_box(add_panel(page, texts::kResetTitle, kPadding, kAtStart), kFullWidth, LV_SIZE_CONTENT);
    set_row(column, kAtStart);
    lv_obj_set_flex_flow(column, LV_FLEX_FLOW_ROW_WRAP);
    set_padding(column, kPadding);
    set_gap(column, kButtonGap, 0);
    return column;
}

[[nodiscard]] ResetChoice erasing(const char* text, ResetKind kind, const Corrections& corrections) {
    return {.text = text, .message = text, .kind = kind, .asks_first = corrections.erasing_asks_first};
}

[[nodiscard]] ResetChoice restarting(const Corrections& corrections) {
    return {
        .text = corrections.erasing_asks_first ? texts::kRestart : texts::kRestartOfTheOriginal,
        .message = "",
        .kind = ResetKind::RestartOnly,
        .asks_first = false,
    };
}

}  // namespace

void ResetQuestion::ask(lv_obj_t* label, const char* text) {
    withdraw();
    label_ = label;
    text_ = text;
    asked_ms_ = lv_tick_get();
    lv_label_set_text_static(label, words_);
}

void ResetQuestion::withdraw() {
    if (label_ != nullptr) {
        lv_label_set_text_static(label_, text_);
        label_ = nullptr;
    }
}

void ResetQuestion::withdraw_if_old() {
    if (lv_tick_elaps(asked_ms_) > kAnswerWithinMs) {
        withdraw();
    }
}

bool ResetQuestion::could_be_read_before(std::uint32_t touched_ms) const {
    // Counted back from now, so that a wrap of the counter in between does not matter.
    return lv_tick_elaps(asked_ms_) >= lv_tick_elaps(touched_ms) + kReadingMs;
}

ResetButton::ResetButton(lv_obj_t* column, const ResetChoice& choice, ResetQuestion& question, Actions& actions,
                         Navigator& navigator)
    : choice_(choice), question_(question), actions_(actions), navigator_(navigator) {
    lv_obj_t* button = lv_btn_create(column);
    lv_obj_set_size(button, kFullWidth, kButtonHeight);
    lv_obj_set_style_bg_color(button, lv_color_hex(palette::kTile), LV_PART_MAIN);
    lv_obj_set_style_border_color(button, lv_color_hex(palette::kTileBorder), LV_PART_MAIN);
    lv_obj_set_style_border_width(button, 1, LV_PART_MAIN);
    label_ = lv_label_create(button);
    lv_label_set_text_static(label_, choice_.text);
    lv_obj_center(label_);
    on_event<&ResetButton::touched>(button, LV_EVENT_PRESSED, this);
    on_event<&ResetButton::tapped>(button, LV_EVENT_CLICKED, this);
}

bool ResetButton::may_act() {
    if (!choice_.asks_first) {
        return true;
    }
    question_.withdraw_if_old();
    if (!question_.is_on(label_)) {
        question_.ask(label_, choice_.text);
        return false;
    }
    return question_.could_be_read_before(touched_ms_);
}

void ResetButton::tapped() {
    if (!may_act()) {
        return;
    }
    question_.withdraw();
    navigator_.announce_restart(choice_.message);
    actions_.reset(choice_.kind);
}

ResetPage::ResetPage(lv_obj_t* content, Actions& actions, Navigator& navigator, const Corrections& corrections)
    : Page(add_panel_page(content)),
      column_(add_column(container())),
      everything_(column_, erasing(texts::kResetEverything, ResetKind::Everything, corrections), question_, actions,
                  navigator),
      wifi_(column_, erasing(texts::kResetWifi, ResetKind::Wifi, corrections), question_, actions, navigator),
      settings_(column_, erasing(texts::kResetSettings, ResetKind::Settings, corrections), question_, actions,
                navigator),
      restart_(column_, restarting(corrections), question_, actions, navigator) {}

void ResetPage::refresh(const View& view) {
    question_.set_words(view.system.settings_are_closed ? texts::kTapAgainForAll : texts::kTapAgain);
    question_.withdraw_if_old();
}

}  // namespace ot3::screen
