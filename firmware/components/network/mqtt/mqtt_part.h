#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "ot3/network/unit.h"

/// The connection to the user's own MQTT broker as the rest of the network sees it (spec 03d). The PC simulation has a
/// small one of its own.
namespace ot3::network {

struct NetworkState {
    bool is_up = false;                     ///< there is an address
    std::optional<std::int8_t> signal_dbm;  ///< of the Wi-Fi; nothing without it
};

/// For the status line of the screen and the web page.
struct MqttStatus {
    bool in_use = false;  ///< a broker is set
    bool connected = false;
    std::string_view error;  ///< a constant; empty: none since the last connection
};

/// Once, by the main loop, after the settings were loaded. `unit` lives for ever.
void start_mqtt(Unit& unit);
/// Every 250 ms in the task `ha-mqtt`, with or without a network. Can take as long as the broker is slow; the task
/// leaves the watchdog for that time.
void pass_mqtt(const NetworkState& network);
/// May be called from every task, also before start_mqtt().
[[nodiscard]] MqttStatus mqtt_status();

}  // namespace ot3::network
