#include "ot3/mqtt_availability.h"

#include <array>

#include "ot3/mqtt_text.h"

namespace ot3::mqtt {

namespace {

constexpr std::array<std::string_view, kGroups> kNames = {
    "climate",
    "bleSensor",
    "mqttSensor",
    "internalSensor",
    "stm32ExtSensor",
    "diylessOutTempSensor",
    "WeatherApiOutTempSensor",
    "openWeatherMapOutTempSensor",
    "ot",
    "screenDim",
    "screenOff",
    "mqttOutSensor",
};

[[gnu::noinline]] void set(Availability& online, Group group, bool is_online) {
    online.set(static_cast<std::size_t>(group), is_online);
}

}  // namespace

std::string_view name_of(Group group) {
    return std::span(kNames)[static_cast<std::size_t>(group)];
}

Group group_in_use(Group group, bool outside_has_own_group) {
    const bool is_replaced = group == Group::PushedOutside && !outside_has_own_group;
    return is_replaced ? Group::PushedRoom : group;
}

/// A source with a current value is online, whether it is selected or not.
Availability availability_of(const settings::Settings& settings, const LiveValues& live, const MqttDeviations& fixes) {
    Availability online;
    set(online, Group::Climate, true);
    set(online, Group::Bluetooth, live.bluetooth.has_value() && live.bluetooth->connected);
    set(online, Group::PushedRoom, live.pushed_room.connected);
    set(online, Group::Builtin, live.builtin.connected);
    set(online, Group::Wired, live.wired.connected);
    set(online, Group::Diyless, live.diyless.connected);
    set(online, Group::WeatherApi, live.weather_api.connected);
    set(online, Group::OpenWeatherMap, live.open_weather_map.connected);
    set(online, Group::OpenTherm, !live.boiler_lost);
    set(online, Group::ScreenDim, settings.get<settings::Id::DispDimTout>() != 0);
    set(online, Group::ScreenOff, fixes.screen_off_available || settings.get<settings::Id::DispOffTout>() != 0);
    set(online, Group::PushedOutside, live.pushed_outside.connected);
    return online;
}

std::optional<std::string_view> write_availability(const Availability& online, const MqttDeviations& fixes,
                                                   std::span<char> buffer) {
    JsonWriter json(buffer);
    json.open('{');
    for (std::size_t i = 0; i < kGroups; ++i) {
        const auto group = static_cast<Group>(i);
        if (group_in_use(group, fixes.outside_has_own_group) == group) {
            json.name(name_of(group)).text(online.test(i) ? "online" : "offline");
        }
    }
    json.close('}');
    return json.result();
}

}  // namespace ot3::mqtt
