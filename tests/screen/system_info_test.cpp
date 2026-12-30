#include "ot3/screen/system_info.h"

#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "panel.h"

// The texts of the info page that no state of specs/vectors/05d-pages.json shows, and its switch.
namespace {

using ot3::screen::Corrections;
using ot3::screen::kAsTheOriginal;
using ot3::screen::NextPointState;
using ot3::screen::SensorSource;
using ot3::screen::View;
using ot3::screen::Weekday;
using ot3::screen_test::kMenuButton;
using ot3::screen_test::normal_view;
using ot3::screen_test::Panel;

constexpr lv_point_t kNext{446, 256};
constexpr lv_point_t kInfoTile{130, 366};
constexpr lv_point_t kSleepSwitch{51, 440};

View bluetooth_view(std::uint8_t loss_percent) {
    View view;
    view.room_sensor.source = SensorSource::Bluetooth;
    view.system.bluetooth_sensor = {
        .signal_dbm = -100, .battery_mv = 3012, .battery_percent = 100, .packet_loss_percent = loss_percent};
    return view;
}

// Everything between the up time and the time of day.
std::string bluetooth_lines(const View& view, const Corrections& corrections = {}) {
    const std::string all(system_info(view, corrections).view());
    const std::size_t start = all.find('\n', all.find("Up time"));
    return all.substr(start, all.find("\nTime: ") - start);
}

std::string last_line(const View& view) {
    const std::string all(system_info(view, {}).view());
    return all.substr(all.rfind('\n') + 1);
}

TEST_CASE("the values of the sensor are there only if it is the source") {
    View view = bluetooth_view(0);
    CHECK(bluetooth_lines(view) == "\nBLE RSSI, dBm: -100\nBLE battery: 3012mV; 100%\nBLE packet loss: 0%");
    view.system.bluetooth_sensor.signal_dbm = 5;
    CHECK(bluetooth_lines(view) == "\nBLE RSSI, dBm: 5\nBLE battery: 3012mV; 100%\nBLE packet loss: 0%");
    for (const SensorSource source : {SensorSource::BuiltIn, SensorSource::Mqtt, SensorSource::External}) {
        view.room_sensor.source = source;
        CHECK(bluetooth_lines(view).empty());
    }
}

TEST_CASE("as in the original, the packet loss cuts its own text (05d, S3)") {
    const std::string before = "\nBLE RSSI, dBm: -100\nBLE battery: 3012mV; 100%";
    CHECK(bluetooth_lines(bluetooth_view(1), kAsTheOriginal) == before + "BLE packet loss: ");
    CHECK(bluetooth_lines(bluetooth_view(17), kAsTheOriginal) == before + " ");
    CHECK(bluetooth_lines(bluetooth_view(18), kAsTheOriginal) == before);
    CHECK(bluetooth_lines(bluetooth_view(100), kAsTheOriginal) == before);
    // Corrected (B89).
    CHECK(bluetooth_lines(bluetooth_view(3)) == before + "\nBLE packet loss: 3%");
    CHECK(bluetooth_lines(bluetooth_view(100)) == before + "\nBLE packet loss: 100%");
}

TEST_CASE("the next point is there only with the schedule switched on") {
    View view;
    CHECK(last_line(view) == "Schedule: Disabled");
    view.schedule.is_on = true;
    CHECK(last_line(view) == "Setpoint: Undefined");
    view.system.next_point.state = NextPointState::None;
    CHECK(last_line(view) == "Setpoint: Not Set");
    view.system.next_point.state = NextPointState::Unusable;
    CHECK(last_line(view) == "Setpoint: Invalid");
    view.system.next_point = {
        .state = NextPointState::Known, .temperature_c = 5.0F, .day = Weekday::Sunday, .time = "00:00"};
    CHECK(last_line(view) == "Setpoint: 5.0\u00b0 on Sun, 00:00");
}

TEST_CASE("the longest text fits") {
    View view = bluetooth_view(0);
    view.system.firmware_version = "10.10.10-alpha.10";
    view.system.uptime_s = 4294967295;
    view.system.local_time = "2026-01-14 18:24:00";
    view.system.bluetooth_sensor.battery_mv = 65535;
    view.schedule.is_on = true;
    view.system.next_point = {
        .state = NextPointState::Known, .temperature_c = 30.0F, .day = Weekday::Wednesday, .time = "23:59"};
    CHECK(last_line(view) == "Setpoint: 30.0\u00b0 on Wed, 23:59");
}

TEST_CASE("the switch allows and forbids the sleep mode") {
    Panel panel(normal_view());
    panel.tap(kMenuButton);
    panel.tap(kNext);
    panel.tap(kInfoTile);
    REQUIRE(panel.shows("Sleep mode"));
    panel.tap(kSleepSwitch);
    CHECK_FALSE(panel.app.view.system.may_sleep);
    panel.tap(kSleepSwitch);
    CHECK(panel.app.view.system.may_sleep);
    panel.app.view.system.may_sleep = false;
    panel.wait();
    panel.tap(kSleepSwitch);
    CHECK(panel.app.view.system.may_sleep);
    CHECK(panel.app.stores == 3);
}

}  // namespace
