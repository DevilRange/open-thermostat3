#include "ot3/network/network.h"

#include <esp_attr.h>
#include <sdkconfig.h>

#include <optional>

#include "emulated_watch.h"
#include "mqtt_part.h"
#include "ot3/board/time.h"
#include "weather_part.h"
#include "weather_task.h"
#include "web_part.h"
#include "wifi_driver.h"
#include "wifi_part.h"

namespace ot3::network {

namespace {

/// Created by Network::start(), then there for ever.
std::optional<WifiPart>& wifi_part() {
    EXT_RAM_BSS_ATTR static std::optional<WifiPart> instance;  // no interrupt uses it
    return instance;
}

/// The same.
std::optional<WeatherPart>& weather_part() {
    EXT_RAM_BSS_ATTR static std::optional<WeatherPart> instance;
    return instance;
}

WeatherTask& weather_task() {
    static WeatherTask instance;
    return instance;
}

}  // namespace

SensorTopics sensor_topics(bool with_id) {
    const mqtt::DeviceId id(read_mac());
    const mqtt::Topics topics(id, with_id);
    return {.room = topics.command("temperature"), .outside = topics.command("outside_temperature")};
}

void Network::start(Unit& unit, Extent extent, std::span<const ExtraRoute> extra_routes) {
    const Names names = names_of(read_mac());
    WifiPart& wifi = wifi_part().emplace(open_radio(unit.storage(), names), names);
    wifi.start(board::now_ms());
    wifi.show(status_);
    if (extent == Extent::Full) {
        start_mqtt(unit);
    }
    start_web(unit, wifi, extra_routes);
    if (extent == Extent::Full) {
        weather_part().emplace(unit, weather_task());
    }
}

void Network::pass() {
    std::optional<WifiPart>& part = wifi_part();
    if (!part.has_value()) {
        return;
    }
    WifiPart& wifi = *part;
    wifi.pass(board::now_ms());
    wifi.show(status_);
    has_address_ = !status_.station_address.empty();
    const MqttStatus mqtt = mqtt_status();
    status_.mqtt_in_use = mqtt.in_use;
    status_.mqtt_connected = mqtt.connected;
    status_.mqtt_error = mqtt.error;
    if (!is_announced_ && (!status_.station_address.empty() || !status_.setup_address.empty())) {
        is_announced_ = true;
        announce(wifi.names());
    }
    if (const std::optional<Ipv4> address = wifi.setup_address()) {
        serve_setup_dns(*address);
    } else {
        close_setup_dns();
    }
    if (std::optional<WeatherPart>& weather = weather_part(); weather.has_value()) {
        weather->pass(!status_.station_address.empty());
    }
}

void Network::serve_smart_home() {
    NetworkState network{.is_up = has_address_, .signal_dbm = std::nullopt};
    const std::optional<WifiPart>& part = wifi_part();
    if (network.is_up && part.has_value()) {
        network.signal_dbm = part->signal_dbm();
    }
    pass_mqtt(network);
}

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): belongs to the network as everything else
void Network::serve_web() {
#ifdef CONFIG_ETH_USE_OPENETH
    watched_pass_web();
#else
    pass_web();
#endif
}

void Network::start_scan() {
    if (std::optional<WifiPart>& part = wifi_part(); part.has_value()) {
        static_cast<void>(part->wifi().start_search(board::now_ms()));
        part->show(status_);  // the console asks at once whether the search runs
    }
}

void Network::set_wifi(std::string_view name, std::string_view password) {
    std::optional<WifiPart>& part = wifi_part();
    if (!part.has_value()) {  // a start without the network (design decision 68)
        status_.keeping = Status::Keeping::Failed;
        return;
    }
    WifiCredentials network;
    network.name.add(name);
    network.password.add(password);
    part->wifi().replace_network(network, board::now_ms());
    part->show(status_);
}

void Network::forget_wifi() {
    std::optional<WifiPart>& part = wifi_part();
    if (!part.has_value()) {  // a start without the network (design decision 68)
        forget_stored_network();
        return;
    }
    part->wifi().forget_network(board::now_ms());
    part->show(status_);
}

}  // namespace ot3::network
