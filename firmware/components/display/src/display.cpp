#include "ot3/display/display.h"

#include <esp_log.h>

#include "ot3/board/time.h"
#include "ot3/elapsed.h"

namespace ot3::display {
namespace {

constexpr const char* kTag = "display";
constexpr std::uint8_t kDrawEveryPassWhenDark = 7;

}  // namespace

bool Display::start_hardware() {
    panel_.hold_awake();
    touch_.search();
    if (!panel_.start()) {
        ESP_LOGE(kTag, "the panel cannot be started");
        return false;
    }
    touch_.start();
    return true;
}

void Display::start_pages(const screen::View& first_view) {
    connect_lvgl();
    last_tick_ms_ = board::now_ms();
    dimming_.touched(last_tick_ms_);
    screen::Screen& pages = screen_.emplace(actions_, corrections_);
    lv_scr_load(pages.root());
    draw_pages(pages, first_view);
}

void Display::light_up(const LightSettings& settings) {
    set_brightness(settings.active_brightness);
}

void Display::set_brightness(std::uint8_t brightness) {
    brightness_ = brightness;
    panel_.set_brightness(brightness);
}

void Display::connect_lvgl() {
    lv_init();
    lv_disp_draw_buf_init(&lvgl_buffer_, draw_buffer_.data(), nullptr, static_cast<std::uint32_t>(draw_buffer_.size()));
    lv_disp_drv_init(&lvgl_display_);
    lvgl_display_.hor_res = board::Panel::kWidth;
    lvgl_display_.ver_res = board::Panel::kHeight;
    lvgl_display_.draw_buf = &lvgl_buffer_;
    lvgl_display_.flush_cb = &Display::flush;
    lvgl_display_.user_data = this;
    lv_disp_drv_register(&lvgl_display_);

    lv_indev_drv_init(&lvgl_touch_);
    lvgl_touch_.type = LV_INDEV_TYPE_POINTER;
    lvgl_touch_.read_cb = &Display::read_touch;
    lvgl_touch_.user_data = this;
    lv_indev_drv_register(&lvgl_touch_);
}

bool Display::pass(const screen::View& view, const LightSettings& settings) {
    if (!screen_) {
        return false;
    }
    screen::Screen& pages = *screen_;
    settings_ = settings;
    if (touch_wakes_) {
        wake_by_touch(board::now_ms());
    }
    ++passes_without_drawing_;
    // A darker display is served in every 7th pass only, but not under a finger (B133).
    if (brightness_ >= settings.active_brightness || is_touched_ || passes_without_drawing_ >= kDrawEveryPassWhenDark) {
        passes_without_drawing_ = 0;
        draw_pages(pages, view);
    }
    const Light wanted = dimming_.update(board::now_ms(), settings);
    if (wanted == Light::Off) {
        go_dark();
    } else {
        if (light_ == Light::Off && !wake(board::now_ms())) {  // the settings have been changed
            return false;
        }
        const bool bright = wanted == Light::Bright && !settings.previews_dimmed;
        set_brightness(bright ? settings.active_brightness : settings.dimmed_brightness);
    }
    light_ = wanted;
    return light_ != Light::Off;
}

void Display::ask_for(Light light) {
    if (light == Light::Bright) {
        dimming_.touched(board::now_ms());
    } else {
        dimming_.ask_for(light, settings_);
    }
}

/// Also in every further pass while it is dark.
void Display::go_dark() {
    if (!touch_wakes_) {
        waking_since_ms_.reset();
    }
    if (light_ == Light::Off) {
        set_brightness(0);
    } else {
        panel_.turn_off();
        brightness_ = 0;
    }
}

void Display::draw_pages(screen::Screen& pages, const screen::View& view) {
    pages.refresh(view);
    if (light_ != Light::Bright) {
        pages.light_is_low();
    }
    const std::uint32_t now_ms = board::now_ms();
    lv_tick_inc(elapsed_ms(now_ms, last_tick_ms_));
    last_tick_ms_ = now_ms;
    lv_timer_handler();
}

/// False if it must not be now. Then the next pass tries again.
bool Display::wake(std::uint32_t now_ms) {
    constexpr std::uint32_t kLongestWaitMs = 1'000;
    const board::Lock::Use lines = stm_.lines().take_within(0);
    if (!lines) {
        if (stm_.is_in_boot_loader()) {
            waking_since_ms_.reset();
        }
        return false;
    }
    if (!waking_since_ms_.has_value()) {
        waking_since_ms_ = now_ms;
    }
    // Asked only now, because without the lock the next question could go out in between.
    if (elapsed_ms(now_ms, *waking_since_ms_) < kLongestWaitMs && stm_.answer_is_due()) {
        return false;
    }
    waking_since_ms_.reset();
    panel_.turn_on();
    set_brightness(settings_.active_brightness);
    light_ = Light::Bright;
    return true;
}

/// A touch during an update of the STM32 is forgotten, any other one wakes the display.
void Display::wake_by_touch(std::uint32_t now_ms) {
    if (wake(now_ms)) {
        touch_wakes_ = false;
        dimming_.touched(now_ms);
    } else {
        touch_wakes_ = !stm_.is_in_boot_loader();
    }
}

void Display::flush(lv_disp_drv_t* driver, const lv_area_t* area, lv_color_t* colors) {
    auto& self = *static_cast<Display*>(driver->user_data);
    const board::ScreenArea target{
        .x = area->x1,
        .y = area->y1,
        .width = area->x2 - area->x1 + 1,
        .height = area->y2 - area->y1 + 1,
    };
    self.panel_.draw(target, colors);
    lv_disp_flush_ready(driver);
}

void Display::read_touch(lv_indev_drv_t* driver, lv_indev_data_t* data) {
    static_cast<Display*>(driver->user_data)->read_touch(*data);
}

void Display::read_touch(lv_indev_data_t& data) {
    const std::optional<board::TouchPoint> point = touch_.poll();
    is_touched_ = point.has_value();
    data.state = LV_INDEV_STATE_RELEASED;
    if (!point.has_value()) {
        waiting_for_release_ = false;
        return;
    }
    if (light_ == Light::Off) {
        waiting_for_release_ = corrections_.waking_touch_presses_nothing;
        wake_by_touch(board::now_ms());
    } else {
        dimming_.touched(board::now_ms());
    }
    if (!waiting_for_release_) {
        data.state = LV_INDEV_STATE_PRESSED;
        data.point = {.x = static_cast<lv_coord_t>(point->x), .y = static_cast<lv_coord_t>(point->y)};
    }
}

}  // namespace ot3::display
