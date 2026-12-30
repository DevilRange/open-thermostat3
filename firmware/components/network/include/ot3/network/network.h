#pragma once

#include <atomic>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "ot3/mqtt_topics.h"
#include "ot3/network/extra_route.h"
#include "ot3/network/unit.h"

namespace ot3::network {

/// What the screen shows of the network. The texts live until the next pass of the main loop.
/// Why there is no connection to the stored network, if that is certain (decision 61).
enum class WifiTrouble : std::uint8_t {
    None,  ///< also while connected, without a stored network and while the set-up network is open
    NotFound,
    CheckPassword,
};

struct Status {
    std::string_view station_address;  ///< empty: not connected
    WifiTrouble trouble = WifiTrouble::None;
    std::string_view setup_address;  ///< empty: the set-up portal is closed
    /// Name of the network to connect to. Empty: none is stored; no value: it could not be read.
    std::optional<std::string_view> stored_name = std::string_view();
    /// Of the network that was entered last. While it is being stored, the unit must not restart; if that has failed,
    /// it will not join this network after a restart, and set_wifi() with the same data tries again.
    enum class Keeping : std::uint8_t { Stored, Storing, Failed };
    Keeping keeping = Keeping::Stored;

    enum class Scan : std::uint8_t { None, Running, Done };
    Scan scan = Scan::None;                   ///< None: none has ended yet, or the last one failed
    std::span<const std::string_view> found;  ///< the best one first, without hidden networks
    /// For each of `found`, whether nobody can join it without a password. False if that is not certain, for example
    /// because one of several routers with this name is open (decision 63).
    std::span<const bool> needs_password;

    bool mqtt_in_use = false;  ///< set up and started
    bool mqtt_connected = false;
    std::string_view mqtt_error;
};

/// Where a temperature for the thermostat is expected at the user's broker (spec 03d, 4.6), whether MQTT is on or not.
struct SensorTopics {
    mqtt::Topic room;
    mqtt::Topic outside;
};
/// `with_id`: setting `mqttIdTopics`.
[[nodiscard]] SensorTopics sensor_topics(bool with_id);

/// How much of the network a start has.
enum class Extent : std::uint8_t {
    Full,
    Reduced,  ///< without MQTT and weather until the next restart (design decision 68)
};

/// Wi-Fi with its set-up portal, web server and MQTT. Everything but serve_smart_home() is called by the main loop.
class Network {
public:
    /// `unit` and `extra_routes` live for ever.
    void start(Unit& unit, Extent extent = Extent::Full, std::span<const ExtraRoute> extra_routes = {});
    /// In every pass: the Wi-Fi.
    void pass();
    /// In every pass, after pass(): web server and WebSocket.
    void serve_web();
    /// Every 250 ms in the task `ha-mqtt`, from its start on. Takes as long as a slow broker does.
    void serve_smart_home();

    [[nodiscard]] const Status& status() const { return status_; }
    /// May be refused; then the state of the scan stays as it is.
    void start_scan();
    /// Stores the network, which takes up to 1.5 s: see Status::keeping. The caller restarts the unit afterwards.
    void set_wifi(std::string_view name, std::string_view password);
    /// Forgets the stored network, so that the portal opens after the restart. The caller restarts the unit.
    void forget_wifi();

private:
    Status status_;
    bool is_announced_ = false;
    std::atomic<bool> has_address_ = false;  // for the task `ha-mqtt`
};

}  // namespace ot3::network
