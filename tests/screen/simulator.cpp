#include "simulator.h"

#include <algorithm>
#include <cstddef>

namespace ot3::screen_test {

Simulator::Simulator()
    : pixels_(static_cast<std::size_t>(kPanelSize) * kPanelSize),
      draw_memory_(static_cast<std::size_t>(kPanelSize) * kBufferLines) {
    if (!lv_is_initialized()) {
        lv_init();
    }
    lv_disp_draw_buf_init(&draw_buffer_, draw_memory_.data(), nullptr, static_cast<std::uint32_t>(draw_memory_.size()));
    lv_disp_drv_init(&display_driver_);
    display_driver_.hor_res = kPanelSize;
    display_driver_.ver_res = kPanelSize;
    display_driver_.draw_buf = &draw_buffer_;
    display_driver_.flush_cb = flush;
    display_driver_.user_data = this;
    display_ = lv_disp_drv_register(&display_driver_);
    lv_disp_set_default(display_);
    empty_ = lv_scr_act();

    lv_indev_drv_init(&finger_driver_);
    finger_driver_.type = LV_INDEV_TYPE_POINTER;
    finger_driver_.read_cb = read_finger;
    finger_driver_.user_data = this;
    finger_ = lv_indev_drv_register(&finger_driver_);
}

Simulator::~Simulator() {
    lv_indev_delete(finger_);
    lv_disp_remove(display_);
    // LVGL puts its drawing context into our driver when the display is registered, and leaves it there on removal.
    display_driver_.draw_ctx_deinit(&display_driver_, display_driver_.draw_ctx);
    lv_mem_free(display_driver_.draw_ctx);
}

void Simulator::clear() {
    lift();
    lv_indev_reset(finger_, nullptr);
    lv_scr_load(empty_);
}

void Simulator::run(std::uint32_t time_ms) {
    for (std::uint32_t passed_ms = 0; passed_ms < time_ms; passed_ms += kPassMs) {
        const bool runs = !before_pass_ || before_pass_();
        lv_tick_inc(kPassMs);
        if (runs) {
            lv_timer_handler();
        }
    }
}

void Simulator::press(lv_point_t point) {
    point_ = point;
    pressed_ = true;
}

void Simulator::lift() {
    pressed_ = false;
}

void Simulator::flush(lv_disp_drv_t* driver, const lv_area_t* area, lv_color_t* colors) {
    auto* self = static_cast<Simulator*>(driver->user_data);
    ++self->drawn_areas_;
    const auto width = static_cast<std::size_t>(area->x2 - area->x1 + 1);
    for (std::ptrdiff_t y = area->y1; y <= area->y2; ++y) {
        std::copy_n(colors, width, self->pixels_.begin() + (y * kPanelSize) + area->x1);
        colors += width;
    }
    lv_disp_flush_ready(driver);
}

void Simulator::read_finger(lv_indev_drv_t* driver, lv_indev_data_t* data) {
    const auto* self = static_cast<const Simulator*>(driver->user_data);
    data->point = self->point_;
    data->state = self->pressed_ ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

}  // namespace ot3::screen_test
