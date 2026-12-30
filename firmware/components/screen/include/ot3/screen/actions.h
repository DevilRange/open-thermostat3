#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "ot3/screen/view.h"

namespace ot3::screen {

// What the form of the schedule page gives.
struct NewSchedulePoint {
    std::array<bool, kDaysPerWeek> days{};  // from Monday; possibly none
    std::uint8_t hour = 0;
    std::uint8_t minute = 0;
    std::int16_t temperature_tenths_c = 0;
};

enum class ResetKind : std::uint8_t { Everything, Wifi, Settings, RestartOnly };

// What the user does. The application stores the value, and the very next View must contain it: the pages keep no value
// of their own, so an older one would turn the ring back and "+" would count from it.
class Actions {
public:
    virtual void set_heating_mode(HeatingMode mode) = 0;
    // The screen keeps to the limits in what it stores, but it does not bring back a value from elsewhere that lies
    // outside (B86): the application has to.
    virtual void set_room_target(float target_c) = 0;
    virtual void set_flow_target(float target_c) = 0;
    virtual void set_water_on(bool on) = 0;
    virtual void set_water_target(float target_c) = 0;

    virtual void set_sensor_source(SensorSource source) = 0;
    // True if one was started: not while one runs or Bluetooth is not ready. The addresses found before are forgotten.
    [[nodiscard]] virtual bool start_bluetooth_scan() = 0;
    // The text lives only as long as the call.
    virtual void set_bluetooth_sensor(std::string_view address) = 0;

    virtual void set_schedule_on(bool on) = 0;
    // `index`: in ScheduleView::days of the last View. This very point has to go, also if the day has several with the
    // same time (the original removes the first of those).
    virtual void delete_schedule_point(Weekday day, std::size_t index) = 0;
    // On every chosen day, also if there is a point with the same time already. False if the schedule would get too
    // long to be stored (B22): then no day has got the point.
    [[nodiscard]] virtual bool add_schedule_point(const NewSchedulePoint& point) = 0;

    // May be refused, the scan state then stays as it is. The page does not ask again by itself.
    virtual void start_wifi_scan() = 0;
    // From the next View on, `WifiView::keeping` tells whether it is stored.
    virtual void set_wifi(std::string_view name, std::string_view password) = 0;
    // These two end with a restart. The message for it is on the screen already; it should stay there for 3 s.
    virtual void restart() = 0;
    virtual void reset(ResetKind kind) = 0;
    virtual void set_sleep_allowed(bool allowed) = 0;

    virtual void set_brightness(std::uint8_t value) = 0;
    virtual void set_dimmed_brightness(std::uint8_t value) = 0;
    // While on, the panel is as bright as it is when dimmed.
    virtual void preview_dimmed_brightness(bool on) = 0;
    virtual void set_dim_time(std::uint8_t seconds) = 0;
    virtual void set_off_time(std::uint8_t seconds) = 0;

protected:
    Actions() = default;
    Actions(const Actions&) = default;
    Actions(Actions&&) = default;
    Actions& operator=(const Actions&) = default;
    Actions& operator=(Actions&&) = default;
    ~Actions() = default;
};

}  // namespace ot3::screen
