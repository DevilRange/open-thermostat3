#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "json.h"
#include "ot3/screen/actions.h"
#include "ot3/screen/view.h"
#include "ot3/trouble.h"
#include "stored_week.h"

namespace ot3::screen_test {

// Stands in for the application: holds the input of a state in the form of specs/vectors/05d-pages.json, turns it into
// the View of the screen, and stores what the user sets.
class Thermostat final : public screen::Actions {
public:
    explicit Thermostat(Json input);

    void change(const Json& input);
    // Valid until the next call or change.
    [[nodiscard]] screen::View view();
    // Settings changed by the user since the last forget_stored(), by storage key; only those that really differ.
    [[nodiscard]] Json stored() const;
    void forget_stored() { before_ = input_["settings"]; }
    // What the user asked for that is no setting, in the words of the data.
    [[nodiscard]] const std::vector<std::string>& requests() const { return requests_; }
    // Time that goes by, for the time since the start.
    void run(std::uint32_t time_ms) { running_ms_ += time_ms; }
    [[nodiscard]] bool is_dimmed() const { return shows_dimmed_brightness_; }
    // Of the panel, 0 to 255.
    [[nodiscard]] std::int64_t brightness() const;

    void set_heating_mode(screen::HeatingMode mode) override;
    void set_room_target(float target_c) override;
    void set_flow_target(float target_c) override;
    void set_water_on(bool on) override;
    void set_water_target(float target_c) override;
    void set_sensor_source(screen::SensorSource source) override;
    bool start_bluetooth_scan() override {
        requests_.emplace_back("ble scan");
        return true;
    }
    void set_bluetooth_sensor(std::string_view address) override;
    void start_wifi_scan() override {}
    void set_wifi(std::string_view name, std::string_view password) override;
    void restart() override {}
    void reset(screen::ResetKind kind) override;
    void set_sleep_allowed(bool allowed) override;
    void set_schedule_on(bool on) override;
    void delete_schedule_point(screen::Weekday day, std::size_t index) override;
    bool add_schedule_point(const screen::NewSchedulePoint& point) override;
    void set_brightness(std::uint8_t value) override;
    void set_dimmed_brightness(std::uint8_t value) override;
    void preview_dimmed_brightness(bool on) override { shows_dimmed_brightness_ = on; }
    void set_dim_time(std::uint8_t seconds) override;
    void set_off_time(std::uint8_t seconds) override;

private:
    [[nodiscard]] screen::HeatingView heating() const;
    [[nodiscard]] screen::WaterView water() const;
    [[nodiscard]] screen::BoilerView boiler();
    [[nodiscard]] std::string_view trouble();
    [[nodiscard]] bool is_room_known() const;
    [[nodiscard]] screen::BluetoothView bluetooth();
    [[nodiscard]] screen::NetworkView network() const;
    [[nodiscard]] screen::ScheduleView schedule();
    [[nodiscard]] screen::WifiView wifi();
    [[nodiscard]] screen::SystemView system();
    [[nodiscard]] screen::DisplayView display() const;
    void store(const std::string& key, Json value);

    Json input_;
    Json before_;
    std::vector<std::string_view> found_sensors_;
    TroubleLine trouble_;
    std::vector<std::string_view> networks_;
    std::string local_time_;
    std::uint32_t running_ms_ = 0;
    StoredWeek week_{"{}"};
    std::vector<std::string> requests_;
    bool shows_dimmed_brightness_ = false;
};

}  // namespace ot3::screen_test
