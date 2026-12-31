#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "ot3/screen/actions.h"
#include "ot3/screen/screen.h"
#include "ot3/screen/view.h"
#include "simulator.h"

namespace ot3::screen_test {

inline constexpr std::uint32_t kTapMs = 120;
inline constexpr std::uint32_t kPauseMs = 400;
// Long enough for the ring to arrive: it follows the finger with at most 720 degrees per second.
inline constexpr std::uint32_t kTurnMs = 1000;

inline constexpr lv_point_t kMenuButton{436, 76};
// On the heating page.
inline constexpr lv_point_t kMinus{202, 440};
inline constexpr lv_point_t kPlus{278, 440};
inline constexpr lv_point_t kRingTop{240, 60};
inline constexpr lv_point_t kRingEnd{374, 376};  // close to the highest value
// Places on the ring, counted from its start.
inline constexpr lv_point_t kRing124Degrees{202, 60};
inline constexpr lv_point_t kRing230Degrees{419, 258};

// The application: takes over what is set, and counts how often.
class Application final : public screen::Actions {
public:
    screen::View view;
    int stores = 0;
    int restarts = 0;  // without those of `resets`
    int bluetooth_scans = 0;
    bool is_bluetooth_ready = true;
    bool forgets_addresses = false;  // when a scan starts, as the thermostat does
    int wifi_scans = 0;
    bool refuses_wifi_scan = false;
    bool is_schedule_full = false;
    bool shows_dimmed_brightness = false;
    std::string bluetooth_address;
    // From Monday. Shown by the view once show_points() was called.
    std::array<std::vector<screen::SchedulePoint>, screen::kDaysPerWeek> points;
    std::vector<screen::NewSchedulePoint> new_points;
    std::string wifi_name;
    std::string wifi_password;
    std::vector<screen::ResetKind> resets;
    std::function<void()> before_restart = [] {};  // where the device would stand still and then restart

    void show_points();

    void set_heating_mode(screen::HeatingMode mode) override;
    void set_room_target(float target_c) override;
    void set_flow_target(float target_c) override;
    void set_water_on(bool on) override;
    void set_water_target(float target_c) override;
    void set_sensor_source(screen::SensorSource source) override;
    bool start_bluetooth_scan() override {
        const bool can_start = is_bluetooth_ready && !view.bluetooth.is_scanning;
        bluetooth_scans += can_start ? 1 : 0;
        if (can_start && forgets_addresses) {
            view.bluetooth.found = {};
        }
        return can_start;
    }
    void set_bluetooth_sensor(std::string_view address) override;
    void start_wifi_scan() override {
        ++wifi_scans;
        if (!refuses_wifi_scan) {
            view.wifi.scan = screen::WifiScan::Running;
        }
    }
    void set_wifi(std::string_view name, std::string_view password) override;
    void restart() override;
    void reset(screen::ResetKind kind) override;
    void set_sleep_allowed(bool allowed) override;
    void set_schedule_on(bool on) override;
    void delete_schedule_point(screen::Weekday day, std::size_t index) override;
    bool add_schedule_point(const screen::NewSchedulePoint& point) override;
    void set_brightness(std::uint8_t value) override;
    void set_dimmed_brightness(std::uint8_t value) override;
    void preview_dimmed_brightness(bool on) override { shows_dimmed_brightness = on; }
    void set_dim_time(std::uint8_t seconds) override;
    void set_off_time(std::uint8_t seconds) override;
};

// The whole screen with an application behind it, a finger in front of it, and the time between.
class Panel {
public:
    explicit Panel(const screen::View& view, const screen::Corrections& corrections = {});
    ~Panel();
    Panel(const Panel&) = delete;
    Panel(Panel&&) = delete;
    Panel& operator=(const Panel&) = delete;
    Panel& operator=(Panel&&) = delete;

    void press(lv_point_t point, std::uint32_t time_ms);
    void lift(std::uint32_t time_ms = kPauseMs);
    void hold(lv_point_t point, std::uint32_t time_ms) {
        press(point, time_ms);
        lift();
    }
    void tap(lv_point_t point) { hold(point, kTapMs); }
    void wait(std::uint32_t time_ms = kPauseMs) { simulator_.run(time_ms); }
    void light_goes_down() { screen_.light_is_low(); }
    void show_message(std::string_view text) { screen_.show_message(text); }

    [[nodiscard]] int drawn_areas() const { return simulator_.drawn_areas(); }
    [[nodiscard]] const std::vector<lv_color_t>& pixels() const { return simulator_.pixels(); }
    // Texts of all labels that are shown, in drawing order.
    [[nodiscard]] std::vector<std::string> texts() const;
    [[nodiscard]] bool shows(const std::string& text) const;
    // The lines in all drop-down fields that are shown: the chosen one, or the fixed text of the field.
    [[nodiscard]] std::vector<std::string> choices() const;
    // The text next to every checkbox that is shown and ticked.
    [[nodiscard]] std::vector<std::string> ticked() const;
    // Of every tab view that is shown and has a single tab: the name of that tab.
    [[nodiscard]] std::vector<std::string> titles() const;
    // Values of all rings that are shown, in the units of the ring.
    [[nodiscard]] std::vector<int> rings() const;
    // How far the coloured part of every ring that is shown reaches, in degrees.
    [[nodiscard]] std::vector<int> ring_lengths() const;

    Application app;

private:
    Simulator simulator_;
    screen::Screen screen_;
};

// Everything in order: boiler and sensor answer, 20 °C in the room, 45 °C flow, limits 5 to 30 °C in steps of 0.5 °C.
[[nodiscard]] screen::View normal_view();
[[nodiscard]] screen::View heating_view(screen::HeatingMode mode, float room_target_c = 21.5F);

}  // namespace ot3::screen_test
