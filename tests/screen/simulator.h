#pragma once
#include <lvgl.h>

#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace ot3::screen_test {

inline constexpr int kPanelSize = 480;
inline constexpr std::uint32_t kPassMs = 40;

// LVGL with a display in memory and a finger. Time passes only through run(). One at a time: LVGL has a single global
// state.
class Simulator {
public:
    Simulator();
    ~Simulator();
    Simulator(const Simulator&) = delete;
    Simulator(Simulator&&) = delete;
    Simulator& operator=(const Simulator&) = delete;
    Simulator& operator=(Simulator&&) = delete;

    // Called at the start of every pass. If it returns false, LVGL does not run in this pass.
    void before_each_pass(std::function<bool()> callback) { before_pass_ = std::move(callback); }
    void run(std::uint32_t time_ms);
    void press(lv_point_t point);
    void lift();
    // Shows an empty screen, so that the one shown before can be deleted.
    void clear();

    // How many areas were drawn since the start.
    [[nodiscard]] int drawn_areas() const { return drawn_areas_; }
    [[nodiscard]] const std::vector<lv_color_t>& pixels() const { return pixels_; }

private:
    static void flush(lv_disp_drv_t* driver, const lv_area_t* area, lv_color_t* colors);
    static void read_finger(lv_indev_drv_t* driver, lv_indev_data_t* data);

    static constexpr int kBufferLines = 30;
    std::vector<lv_color_t> pixels_;
    std::vector<lv_color_t> draw_memory_;
    lv_disp_draw_buf_t draw_buffer_{};
    lv_disp_drv_t display_driver_{};
    lv_indev_drv_t finger_driver_{};
    lv_disp_t* display_ = nullptr;
    lv_indev_t* finger_ = nullptr;
    lv_obj_t* empty_ = nullptr;
    lv_point_t point_{};
    bool pressed_ = false;
    int drawn_areas_ = 0;
    std::function<bool()> before_pass_;
};

}  // namespace ot3::screen_test
