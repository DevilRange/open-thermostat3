#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "ot3/bluetooth/radio.h"
#include "ot3/bluetooth/radio_watch.h"
#include "ot3/bluetooth/thermometer_reader.h"
#include "ot3/board/pinned.h"
#include "ot3/control_settings.h"
#include "ot3/orders.h"
#include "ot3/screen/view.h"
#include "ot3/sensor_rules.h"
#include "ot3/sensors_ble_scan_list.h"
#include "ot3/sensors_ble_thermometer.h"

namespace ot3::app {

/// The Bluetooth thermometer (spec 05b, section 7): keeps the radio listening, gives its packets to the thermometer
/// and to the search of the user, and reads thermometers with the maker's firmware over a connection. Belongs to the
/// main loop, except for start(). NimBLE stays on all the time; the original stops it while it is not needed, which
/// can end all Bluetooth until a restart (B124).
class BluetoothPart : private board::Pinned {
public:
    BluetoothPart() : thermometer_(sensors::SensorDeviations{}) {}

    /// In the task `OT Init`, before the first pass().
    void set_up();
    /// In the same task, after the link to the boiler is set up: the radio may take as long as it likes.
    void start_radio() { radio_.start(); }
    /// In every pass of the main loop, with the settings of the moment.
    void pass(std::uint32_t now_ms, control::RoomSource source, std::string_view address);

    /// The user searches for thermometers. False if a search runs already or the radio does not work.
    [[nodiscard]] bool start_search(std::uint32_t now_ms);
    [[nodiscard]] bool is_searching() const { return search_started_ms_.has_value(); }
    /// Also while the search runs.
    [[nodiscard]] std::span<const sensors::FoundThermometer> found() const { return list_.devices(); }

    /// As the room temperature. Of the same time as the last pass().
    [[nodiscard]] control::SensorReading reading(std::uint32_t now_ms) const;
    [[nodiscard]] const sensors::BleThermometer& thermometer() const { return thermometer_; }
    /// Since the last value of the thermometer with this address, whether it still counts or not; see
    /// control::Freshness::age_ms().
    [[nodiscard]] std::optional<std::uint32_t> age_ms(std::uint32_t now_ms) const { return freshness_.age_ms(now_ms); }
    /// The texts live until the next call.
    void show(screen::View& view);

private:
    /// Whether the value still counts is up to BleThermometer, so the limit here has no effect.
    [[nodiscard]] static control::Freshness no_value_yet() { return control::Freshness(control::Freshness::kOldestMs); }
    void choose(std::uint32_t now_ms, bool is_chosen, std::string_view address);
    void take_packets(std::uint32_t now_ms);
    /// After each packet and each read. Whether it gave a value; if not, the log hears of an impossible one.
    void note_value(std::uint32_t now_ms, bool has_come);
    /// One step in each pass, so that nobody waits for the thermometer. That each step has a time limit replaces the
    /// original's guard against a read that hangs.
    void read_over_connection(std::uint32_t now_ms);
    /// The radio is silent unless Bluetooth is the room source or the user searches. It does not listen for a
    /// thermometer that is read over a connection.
    void keep_listening(std::uint32_t now_ms, bool is_chosen);
    void end_search_if_done(std::uint32_t now_ms);
    [[nodiscard]] bool listen(std::uint32_t now_ms, std::uint32_t duration_ms);
    void reset_if_stuck(std::uint32_t now_ms, bool is_chosen);

    bluetooth::Radio radio_;
    bluetooth::ThermometerReader reader_;
    bluetooth::RadioWatch watch_;
    sensors::BleThermometer thermometer_;
    control::Freshness freshness_ = no_value_yet();  // only for the age that is shown
    sensors::ScanList list_;
    std::optional<std::uint32_t> search_started_ms_;
    bool search_listens_ = false;             // false: the radio still has to give up an attempt to connect
    std::optional<std::uint32_t> failed_ms_;  // when listening could not start, until it does
    bool told_invalid_ = false;               // the log knows that the present address is invalid
    std::array<sensors::BleAddressText, sensors::ScanList::kMost> address_texts_{};
    std::array<std::string_view, sensors::ScanList::kMost> shown_addresses_;
};

}  // namespace ot3::app
