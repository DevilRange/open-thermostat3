#pragma once
#include <lvgl.h>

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "ot3/screen/actions.h"
#include "ot3/screen/corrections.h"
#include "ot3/screen/line_text.h"
#include "ot3/screen/page.h"
#include "ot3/screen/scan_arrow.h"
#include "ot3/screen/view.h"

namespace ot3::screen {

// "WiFi Settings" (specs/05d-screen-design.md, section 12).
class WifiPage final : public Page {
public:
    // All must live as long as the page.
    WifiPage(lv_obj_t* content, Actions& actions, Navigator& navigator, const Corrections& corrections);
    void refresh(const View& view) override;
    void left() override { answer_ = Answer::None; }
    // For the moment until the network is stored, so that the message before the restart cannot be missed.
    [[nodiscard]] bool hides_menu_button() const override { return is_storing_; }

private:
    // To the last "OK", if the network was not stored. It stays until the next one or until the page is left; those
    // that refuse also until the user has done what is missing.
    enum class Answer : std::uint8_t { None, NotSaved, NameMissing, PasswordMissing };

    void show_names(std::span<const std::string_view> found);
    void follow_storing(WifiKeeping keeping);
    void show_line(const View& view);
    [[nodiscard]] Answer objection() const;
    [[nodiscard]] bool is_password_empty() const;
    void arrow_tapped();
    void another_chosen();
    void confirmed();

    Actions& actions_;
    Navigator& navigator_;
    Corrections corrections_;
    lv_obj_t* panel_;
    lv_obj_t* row_;
    lv_obj_t* list_;
    ScanArrow arrow_;
    lv_obj_t* password_;
    lv_obj_t* line_ = nullptr;           // one line between title and list, from its first text on
    std::optional<WifiScan> last_scan_;  // at the last refresh
    bool has_names_ = false;             // since the start of the device
    bool has_new_result_ = false;        // of a scan, not yet in the list
    bool is_storing_ = false;            // since "OK"
    bool needs_password_ = false;        // the chosen network, by the last scan
    Answer answer_ = Answer::None;
    LineText lost_name_;  // first line of the list: was in the field, but the last scan did not find it
};

}  // namespace ot3::screen
