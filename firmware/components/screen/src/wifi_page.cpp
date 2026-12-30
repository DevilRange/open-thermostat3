#include "ot3/screen/wifi_page.h"

#include <algorithm>
#include <cstddef>
#include <string_view>

#include "assets.h"
#include "option_list.h"
#include "palette.h"
#include "panel_page.h"
#include "texts.h"
#include "widgets.h"

namespace ot3::screen {
namespace {

constexpr lv_coord_t kFullWidth = LV_PCT(100);
constexpr Padding kPanelPadding{.top = 8, .right = 8, .bottom = 8, .left = 8};
constexpr lv_coord_t kKeyboardHeight = 160;
constexpr lv_coord_t kBandTop = 48;  // free between title and list
constexpr lv_coord_t kBandHeight = 38;
// In bytes. The original cuts longer names, which can then never connect (B24).
constexpr std::size_t kLongestName = 32;
constexpr std::size_t kLongestNameOfTheOriginal = 19;

[[nodiscard]] lv_obj_t* add_password(lv_obj_t* panel) {
    lv_obj_t* password = lv_textarea_create(panel);
    lv_obj_set_size(password, kFullWidth, LV_SIZE_CONTENT);
    lv_textarea_set_placeholder_text(password, texts::kPassword);
    lv_textarea_set_password_mode(password, true);
    return password;
}

[[nodiscard]] lv_obj_t* add_keyboard(lv_obj_t* panel, lv_obj_t* field) {
    lv_obj_t* keyboard = lv_keyboard_create(panel);
    lv_obj_set_size(keyboard, kFullWidth, kKeyboardHeight);
    lv_obj_set_style_bg_color(keyboard, lv_color_hex(palette::kBackground), LV_PART_MAIN);
    lv_keyboard_set_textarea(keyboard, field);
    return keyboard;
}

// Lies in the free band above the list and moves nothing.
[[nodiscard]] lv_obj_t* add_free_line(lv_obj_t* panel) {
    const lv_coord_t height = lv_font_get_line_height(&fonts::kDefault);
    lv_obj_t* line = add_label(panel, fonts::kDefault, palette::kPanelText);
    lv_obj_add_flag(line, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_label_set_long_mode(line, LV_LABEL_LONG_CLIP);
    lv_obj_set_size(line, kFullWidth, height);
    lv_obj_align(line, LV_ALIGN_TOP_MID, 0, static_cast<lv_coord_t>(kBandTop + ((kBandHeight - height) / 2)));
    lv_label_set_text_static(line, "");
    return line;
}

// In the middle, but a text that is too long is cut at its end only.
void place_text(lv_obj_t* line) {
    lv_obj_update_layout(line);  // a new line has no width yet
    lv_point_t size;
    lv_txt_get_size(&size, lv_label_get_text(line), lv_obj_get_style_text_font(line, LV_PART_MAIN), 0, 0, LV_COORD_MAX,
                    LV_TEXT_FLAG_NONE);
    const bool fits = size.x <= lv_obj_get_content_width(line);
    lv_obj_set_style_text_align(line, fits ? LV_TEXT_ALIGN_CENTER : LV_TEXT_ALIGN_LEFT, LV_PART_MAIN);
}

[[nodiscard]] bool needs_password(const WifiView& wifi, std::string_view name) {
    for (std::size_t i = 0; i < std::min(wifi.found.size(), wifi.needs_password.size()); ++i) {
        if (wifi.needs_password[i] && wifi.found[i] == name) {
            return true;
        }
    }
    return false;
}

}  // namespace

WifiPage::WifiPage(lv_obj_t* content, Actions& actions, Navigator& navigator, const Corrections& corrections)
    : Page(add_panel_page(content)),
      actions_(actions),
      navigator_(navigator),
      corrections_(corrections),
      panel_(
          add_panel(container(), texts::kWifiTitle, kPanelPadding,
                    {.main = LV_FLEX_ALIGN_START, .cross = LV_FLEX_ALIGN_START, .lines = LV_FLEX_ALIGN_SPACE_BETWEEN})),
      row_(add_list_row(panel_, kNoPadding)),
      list_(add_option_list(row_)),
      arrow_(row_),
      password_(add_password(panel_)) {
    lv_dropdown_set_text(list_, texts::kNoNamesYet);
    on_event<&WifiPage::arrow_tapped>(arrow_.element(), LV_EVENT_CLICKED, this);
    on_event<&WifiPage::another_chosen>(list_, LV_EVENT_VALUE_CHANGED, this);
    on_event<&WifiPage::confirmed>(add_keyboard(panel_, password_), LV_EVENT_READY, this);
}

// As the original: until names were found for the first time, the page answers "none yet" and "failed" with a scan,
// once each time; afterwards only the arrow does. Names and choice stay until a scan has found some.
void WifiPage::refresh(const View& view) {
    const WifiScan scan = view.wifi.scan;
    const bool is_new = last_scan_ != scan;
    last_scan_ = scan;
    arrow_.show_scanning(scan == WifiScan::Running);
    if (scan == WifiScan::None && is_new && !has_names_) {
        actions_.start_wifi_scan();
    }
    has_new_result_ = scan == WifiScan::Done && (is_new || has_new_result_);
    if (scan == WifiScan::Done && !view.wifi.found.empty() && !lv_dropdown_is_open(list_)) {
        show_names(view.wifi.found);
    }
    needs_password_ = needs_password(view.wifi, chosen_option(list_).view());
    follow_storing(view.wifi.keeping);
    show_line(view);
}

void WifiPage::follow_storing(WifiKeeping keeping) {
    if (!is_storing_ || keeping == WifiKeeping::Storing) {
        return;
    }
    is_storing_ = false;
    if (keeping == WifiKeeping::Failed) {
        answer_ = Answer::NotSaved;
        return;
    }
    navigator_.announce_restart(texts::kWifiStored);
    actions_.restart();
}

void WifiPage::show_line(const View& view) {
    const bool is_name_there = answer_ == Answer::NameMissing && !chosen_option(list_).view().empty();
    const bool is_password_there = answer_ == Answer::PasswordMissing && !is_password_empty();
    if (is_name_there || is_password_there) {
        answer_ = Answer::None;
    }
    LineText line;
    if (answer_ == Answer::NotSaved) {
        line.append(texts::kNotSaved);
    } else if (answer_ == Answer::NameMissing) {
        line.append(texts::kNameMissing);
    } else if (answer_ == Answer::PasswordMissing) {
        line.append(texts::kPasswordMissing);
    } else if (corrections_.wifi_trouble_shown && view.wifi.trouble != WifiTrouble::None) {
        line.append(view.wifi.trouble == WifiTrouble::NotFound ? texts::kNetworkNotFound : texts::kCheckPassword)
            .append(view.network.stored_name.value_or(""));
    }
    if (line_ == nullptr && !line.view().empty()) {
        line_ = add_free_line(panel_);
    }
    if (line_ != nullptr && set_text(line_, line)) {
        place_text(line_);
    }
}

// The original always goes to the first line, so that "OK" stores a network that nobody chose (B140).
void WifiPage::show_names(std::span<const std::string_view> found) {
    if (!has_new_result_ && has_options(list_, lost_name_.view(), found)) {
        return;
    }
    has_new_result_ = false;
    const LineText shown = chosen_option(list_);  // empty before the first names; then the first line is chosen
    const bool is_kept = corrections_.network_choice_kept;
    const bool is_lost = is_kept && std::ranges::find(found, shown.view()) == found.end();
    lost_name_ = is_lost ? shown : LineText();
    set_options(list_, lost_name_.view(), found);
    if (is_kept) {
        choose_option(list_, shown.view());
    }
    if (!has_names_) {
        has_names_ = true;
        lv_dropdown_set_text(list_, nullptr);  // from now on the field shows the chosen name
    }
}

void WifiPage::arrow_tapped() {
    if (last_scan_ != WifiScan::Running) {
        actions_.start_wifi_scan();
    }
}

void WifiPage::another_chosen() {
    if (answer_ == Answer::PasswordMissing) {
        answer_ = Answer::None;
    }
}

bool WifiPage::is_password_empty() const {
    return std::string_view(lv_textarea_get_text(password_)).empty();
}

WifiPage::Answer WifiPage::objection() const {
    if (corrections_.wifi_name_required && chosen_option(list_).view().empty()) {
        return Answer::NameMissing;
    }
    if (corrections_.wifi_password_required && needs_password_ && is_password_empty()) {
        return Answer::PasswordMissing;
    }
    return Answer::None;
}

void WifiPage::confirmed() {
    answer_ = objection();
    if (answer_ != Answer::None) {
        return;
    }
    const LineText name = chosen_option(list_);
    const std::size_t longest = corrections_.whole_network_name ? kLongestName : kLongestNameOfTheOriginal;
    is_storing_ = corrections_.wifi_result_awaited;
    if (!is_storing_) {
        navigator_.announce_restart(texts::kWifiStored);
    }
    actions_.set_wifi(name.view().substr(0, longest), lv_textarea_get_text(password_));
    if (!is_storing_) {
        actions_.restart();
    }
}

}  // namespace ot3::screen
