// The console command `ble debug` (specs/05a, section 10).
#include <string_view>

#include "console_answer.h"
#include "console_commands.h"
#include "ot3/number_text.h"
#include "ot3/sensors_ble_packet.h"
#include "ot3/sensors_ble_scan_list.h"

namespace ot3::app {
namespace {

void write_number(double value) {
    control::NumberBuffer number{};
    board::ConsolePort::write(control::write_number(value, control::Digits::Float, number));
}

void say_found(const sensors::FoundThermometer& device) {
    const sensors::BleAddressText address = sensors::to_text(device.address);
    board::ConsolePort::write("found: ");
    board::ConsolePort::write(std::string_view(address.data(), address.size()));
    board::ConsolePort::write(", ");
    if (device.is_connectable) {
        board::ConsolePort::write("read over a connection, ");
    } else {
        write_number(static_cast<double>(device.values.temperature_c));
        board::ConsolePort::write(" degrees, ");
    }
    write_number(device.rssi_dbm);
    say(" dBm");
}

}  // namespace

/// What the web page shows of the chosen thermometer, and what the last search has found.
bool ConsoleCommands::show_bluetooth(Words arguments) {
    if (!arguments.empty()) {
        return false;
    }
    network::Readings readings;
    unit_.read(readings);
    const std::string_view address = settings_.values().get<settings::Id::BleSensorAddr>();
    say("thermometer: ", address.empty() ? "none chosen" : address);
    board::ConsolePort::write("signal: ");
    write_number(readings.bluetooth.signal_dbm);
    board::ConsolePort::write(" dBm, battery: ");
    if (readings.bluetooth.battery_percent.has_value()) {
        write_number(*readings.bluetooth.battery_percent);
        board::ConsolePort::write(" %");
    } else {
        board::ConsolePort::write("--");
    }
    say(", lost: ", readings.bluetooth.loss);
    say("search: ", readings.bluetooth_scan.running ? "running" : "not running");
    for (const sensors::FoundThermometer& device : readings.bluetooth_scan.found) {
        say_found(device);
    }
    return true;
}

}  // namespace ot3::app
