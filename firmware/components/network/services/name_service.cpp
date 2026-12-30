#include <esp_log.h>
#include <esp_mac.h>
#include <mdns.h>

#include <algorithm>
#include <array>
#include <string_view>

#include "wifi_driver.h"

namespace ot3::network {

namespace {

using TextWithEnd = std::array<char, Names::kLongest + 1>;

TextWithEnd with_end(std::string_view text) {
    TextWithEnd result{};
    std::ranges::copy(text, result.begin());
    return result;
}

}  // namespace

mqtt::MacAddress read_mac() {
    mqtt::MacAddress mac{};
    static_cast<void>(esp_read_mac(mac.data(), ESP_MAC_WIFI_STA));  // fails only for an unknown kind of address
    return mac;
}

/// Spec 05a, 8.3.
void announce(const Names& names) {
    constexpr std::uint16_t kPort = 80;
    const TextWithEnd host = with_end(names.host.view());
    const TextWithEnd instance = with_end(names.instance.view());
    const TextWithEnd mac = with_end(names.mac.view());
    mdns_txt_item_t description{.key = "mac", .value = mac.data()};
    esp_err_t result = mdns_init();
    if (result == ESP_OK) {
        result = mdns_hostname_set(host.data());
    }
    if (result == ESP_OK) {
        result = mdns_instance_name_set(instance.data());
    }
    if (result == ESP_OK) {
        result = mdns_service_add(nullptr, "_http", "_tcp", kPort, &description, 1);
    }
    if (result != ESP_OK) {
        ESP_LOGE("mdns", "no names in the network: %s", esp_err_to_name(result));
    }
}

}  // namespace ot3::network
