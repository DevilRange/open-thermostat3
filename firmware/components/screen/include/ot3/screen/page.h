#pragma once
#include <lvgl.h>

#include <cstdint>
#include <string_view>

#include "ot3/screen/view.h"

namespace ot3::screen {

// Everything that can fill the area below the bar.
enum class PageName : std::uint8_t {
    Heating,
    Water,
    Sensor,
    Schedule,
    Wifi,
    Display,
    Info,
    Reset,
    MenuClimate,  // first page of the menu
    MenuDevice,   // second page of the menu
};

// Changes what is shown.
class Navigator {
public:
    virtual void open(PageName page) = 0;
    // Covers everything with this message, for good.
    virtual void announce_restart(std::string_view message) = 0;

protected:
    Navigator() = default;
    Navigator(const Navigator&) = default;
    Navigator(Navigator&&) = default;
    Navigator& operator=(const Navigator&) = default;
    Navigator& operator=(Navigator&&) = default;
    ~Navigator() = default;
};

// One page. Only the shown one is refreshed. LVGL holds its address for events, so it cannot be copied or moved.
class Page {
public:
    Page(const Page&) = delete;
    Page(Page&&) = delete;
    Page& operator=(const Page&) = delete;
    Page& operator=(Page&&) = delete;

    virtual void refresh(const View& view) = 0;
    // The page comes into view; its next refresh follows.
    // EMPTY(on purpose): most pages have nothing to do.
    virtual void opened() {}
    // The user leaves the page by the menu button.
    // EMPTY(on purpose): most pages have nothing to do.
    virtual void left() {}
    // While something covers the page that has to be closed first.
    // EMPTY(on purpose): nothing covers most pages.
    [[nodiscard]] virtual bool hides_menu_button() const { return false; }
    [[nodiscard]] lv_obj_t* container() const { return container_; }

protected:
    explicit Page(lv_obj_t* container) : container_(container) {}
    ~Page() = default;

private:
    lv_obj_t* container_;
};

}  // namespace ot3::screen
