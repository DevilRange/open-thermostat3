#pragma once

#include <lvgl.h>

#include <cstdint>
#include <optional>
#include <span>

#include "ot3/board/i2c_bus.h"
#include "ot3/board/panel.h"
#include "ot3/board/stm_link.h"
#include "ot3/board/touch.h"
#include "ot3/display/dimming.h"
#include "ot3/screen/corrections.h"
#include "ot3/screen/screen.h"

namespace ot3::display {

/// The display with its pages, touch and backlight. The start runs in a task of its own; afterwards only the main loop
/// may use the object.
class Display : private board::Pinned {
public:
    /// LVGL draws 30 lines at a time, as in the original.
    static constexpr std::size_t kDrawLines = 30;
    static constexpr std::size_t kDrawPixels = kDrawLines * board::Panel::kWidth;

    /// `draw_buffer`: kDrawPixels. `pages`: empty, the place for the pages. Only the start and the main loop use both,
    /// no interrupt does, so they may lie in PSRAM. `actions`: what the user does at the screen.
    /// `stm`: shares two pins with the panel, so the display wakes only when nothing is on its way there.
    Display(board::I2cBus& bus, board::StmLink& stm, screen::Actions& actions, std::span<lv_color_t> draw_buffer,
            std::optional<screen::Screen>& pages, const screen::Corrections& corrections)
        : stm_(stm),
          panel_(stm.lines()),
          touch_(bus),
          actions_(actions),
          draw_buffer_(draw_buffer),
          corrections_(corrections),
          screen_(pages) {}

    /// The panel's reset. Takes 122 ms; until its end nothing else of the display may be used.
    static void reset_panel() { board::Panel::reset(); }
    /// Panel and touch, 355 ms with a GT911. False if the panel cannot be started: then there are no pages.
    [[nodiscard]] bool start_hardware();
    /// Draws the first picture.
    void start_pages(const screen::View& first_view);
    /// Before and after the first picture, as the original does it.
    void light_up(const LightSettings& settings);

    /// One pass of the main loop: touch, pages, backlight. Takes 119 ms more when the display wakes and 122 ms more
    /// when it goes off. Returns whether it is on. Does nothing without pages: the unit goes on heating.
    [[nodiscard]] bool pass(const screen::View& view, const LightSettings& settings);

    /// What it shows now, for Home Assistant.
    struct State {
        std::uint8_t brightness = 0;  ///< of the backlight
        Light light = Light::Off;
    };
    [[nodiscard]] State state() const { return screen_ ? State{.brightness = brightness_, .light = light_} : State{}; }

    /// On demand of Home Assistant. Acts in the next pass.
    void ask_for(Light light);

private:
    void connect_lvgl();
    void set_brightness(std::uint8_t brightness);
    void draw_pages(screen::Screen& pages, const screen::View& view);
    void go_dark();
    [[nodiscard]] bool wake(std::uint32_t now_ms);
    void wake_by_touch(std::uint32_t now_ms);
    static void flush(lv_disp_drv_t* driver, const lv_area_t* area, lv_color_t* colors);
    static void read_touch(lv_indev_drv_t* driver, lv_indev_data_t* data);
    void read_touch(lv_indev_data_t& data);

    board::StmLink& stm_;
    board::Panel panel_;
    board::Touch touch_;
    screen::Actions& actions_;
    std::span<lv_color_t> draw_buffer_;
    screen::Corrections corrections_;
    std::optional<screen::Screen>& screen_;
    lv_disp_draw_buf_t lvgl_buffer_{};
    lv_disp_drv_t lvgl_display_{};
    lv_indev_drv_t lvgl_touch_{};

    LightSettings settings_;
    Dimming dimming_;
    Light light_ = Light::Bright;
    std::uint32_t last_tick_ms_ = 0;
    std::uint8_t brightness_ = 0;  // of the backlight now
    std::uint8_t passes_without_drawing_ = 0;
    std::optional<std::uint32_t> waking_since_ms_;  // the display shall wake, but an answer of the boiler is on its way
    bool touch_wakes_ = false;                      // because of a touch
    bool is_touched_ = false;
    bool waiting_for_release_ = false;  // the touch that woke the display does not press anything (B58)
};

}  // namespace ot3::display
