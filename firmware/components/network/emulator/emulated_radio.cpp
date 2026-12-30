#include "emulated_radio.h"

#include <esp_eth.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <esp_pm.h>
#include <nvs.h>

#include <algorithm>
#include <array>
#include <utility>

#include "ot3/board/require.h"
#include "ot3/board/time.h"
#include "ot3/elapsed.h"
#include "wifi_driver.h"

namespace ot3::network {

namespace {

using board::require;

constexpr const char* kArea = "emulator";
constexpr const char* kStoredName = "network";

void write_name(const char* name) {
    nvs_handle_t area = 0;
    require(nvs_open(kArea, NVS_READWRITE, &area));
    require(nvs_set_str(area, kStoredName, name));
    require(nvs_commit(area));
    nvs_close(area);
}

SeenNetwork seen(std::string_view name, std::int8_t signal_dbm) {
    constexpr std::uint8_t kWpa2 = 3;
    SeenNetwork network;
    network.signal_dbm = signal_dbm;
    network.security = kWpa2;
    network.needs_password = true;
    network.name.add(name);
    return network;
}

}  // namespace

EmulatedRadio::EmulatedRadio(Storage storage) : can_store_(storage != Storage::NoFlash) {
    require(esp_netif_init());
    require(esp_event_loop_create_default());
    const esp_netif_config_t config = ESP_NETIF_DEFAULT_ETH();
    esp_netif_t* const interface = esp_netif_new(&config);
    const eth_mac_config_t mac_config = ETH_MAC_DEFAULT_CONFIG();
    const eth_phy_config_t phy_config = ETH_PHY_DEFAULT_CONFIG();
    const esp_eth_config_t driver_config =
        ETH_DEFAULT_CONFIG(esp_eth_mac_new_openeth(&mac_config), esp_eth_phy_new_dp83848(&phy_config));
    esp_eth_handle_t driver = nullptr;
    require(esp_eth_driver_install(&driver_config, &driver));
    require(esp_netif_attach(interface, esp_eth_new_netif_glue(driver)));
    require(esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, take_address, this));
    require(esp_eth_start(driver));
    card_ = driver;
    // The emulator does not come back from light sleep, which starts 60 s after the start.
    esp_pm_lock_handle_t awake = nullptr;
    require(esp_pm_lock_create(ESP_PM_NO_LIGHT_SLEEP, 0, "emulator", &awake));
    require(esp_pm_lock_acquire(awake));
}

void EmulatedRadio::take_address(void* self, esp_event_base_t /*base*/, std::int32_t /*id*/, void* data) {
    const esp_ip4_addr_t& address = static_cast<const ip_event_got_ip_t*>(data)->ip_info.ip;
    static_cast<EmulatedRadio*>(self)->address_ =
        Ipv4{esp_ip4_addr1(&address), esp_ip4_addr2(&address), esp_ip4_addr3(&address), esp_ip4_addr4(&address)};
}

bool EmulatedRadio::start(bool /*with_setup_network*/) {
    next_ = {.kind = RadioEvent::Kind::Started};
    return true;
}

Radio::Attempt EmulatedRadio::connect(const WifiCredentials& network) {
    if (is_cable_out_) {
        tell(ETHERNET_EVENT_CONNECTED);
        is_cable_out_ = false;
    }
    constexpr std::uint8_t kNotFound = 201;
    constexpr std::uint8_t kHandshakeTimeout = 15;
    const bool is_there = network.name.view() != "Nowhere";
    waits_for_address_ = is_there && network.password.view() != "wrong-password";
    if (waits_for_address_) {
        next_ = {.kind = RadioEvent::Kind::Linked};
    } else {
        next_ = {.kind = RadioEvent::Kind::LinkLost, .reason = is_there ? kHandshakeTimeout : kNotFound};
    }
    return Attempt::Begun;
}

void EmulatedRadio::disconnect() {
    waits_for_address_ = false;
    is_up_ = false;
    next_ = {.kind = RadioEvent::Kind::LinkLost};
}

std::optional<RadioEvent> EmulatedRadio::next_event() {
    if (next_.has_value()) {
        return std::exchange(next_, std::nullopt);
    }
    if (is_unsteady_ && is_up_) {
        return go_down();
    }
    const Ipv4 address = address_;
    if (!waits_for_address_ || address == Ipv4{}) {
        return std::nullopt;
    }
    waits_for_address_ = false;
    is_up_ = true;
    up_ms_ = board::now_ms();
    return RadioEvent{.kind = RadioEvent::Kind::Addressed, .address = address};
}

/// Tells the network library that the cable is out or in. The card itself must not be stopped: ESP-IDF's driver goes on
/// at another place of its ring than the emulator's card, and nothing arrives any more.
void EmulatedRadio::tell(eth_event_t event) {
    require(esp_event_post(ETH_EVENT, event, static_cast<const void*>(&card_), sizeof(card_), portMAX_DELAY));
}

/// Nothing while the connection has to stay a little longer, and after the last loss.
std::optional<RadioEvent> EmulatedRadio::go_down() {
    constexpr int kLosses = 100;
    constexpr std::uint32_t kStaysMs = 1000;
    constexpr std::uint8_t kBeaconTimeout = 200;
    if (!has_elapsed(board::now_ms(), up_ms_, kStaysMs)) {
        return std::nullopt;
    }
    multi_heap_info_t memory{};
    heap_caps_get_info(&memory, MALLOC_CAP_INTERNAL);
    ESP_LOGI("emulator", "after %d losses: %zu bytes left, block %zu", losses_, memory.total_free_bytes,
             memory.largest_free_block);
    if (losses_ == kLosses) {
        is_unsteady_ = false;
        return std::nullopt;
    }
    ++losses_;
    tell(ETHERNET_EVENT_DISCONNECTED);
    is_cable_out_ = true;
    is_up_ = false;
    address_ = Ipv4{};
    return RadioEvent{.kind = RadioEvent::Kind::LinkLost, .reason = kBeaconTimeout};
}

std::int8_t EmulatedRadio::signal_dbm() const {
    constexpr std::int8_t kGood = -50;
    return is_up_ ? kGood : std::int8_t{0};
}

bool EmulatedRadio::search() {
    next_ = {.kind = RadioEvent::Kind::SearchEnded, .worked = true};
    return true;
}

std::size_t EmulatedRadio::take_found(std::span<SeenNetwork> target) {
    const std::array around = {seen("Emulated", -48), seen("", -60), seen("Nowhere", -80)};
    const std::size_t count = std::min(around.size(), target.size());
    std::copy_n(around.begin(), count, target.begin());
    return count;
}

std::optional<WifiCredentials> EmulatedRadio::stored() {
    if (!can_store_) {
        return WifiCredentials{};
    }
    std::array<char, WifiCredentials::kLongestName + 1> name{"Emulated"};
    std::size_t size = name.size();
    nvs_handle_t area = 0;
    if (nvs_open(kArea, NVS_READONLY, &area) == ESP_OK) {
        static_cast<void>(nvs_get_str(area, kStoredName, name.data(), &size));
        nvs_close(area);
    }
    WifiCredentials network;
    network.name.add(name.data());
    is_unsteady_ = network.name.view() == "Unsteady";
    return network;
}

bool EmulatedRadio::store(const WifiCredentials& network) {
    if (!can_store_) {
        return false;
    }
    std::array<char, WifiCredentials::kLongestName + 1> name{};
    std::ranges::copy(network.name.view(), name.begin());
    write_name(name.data());
    return true;
}

void EmulatedRadio::forget() {
    if (can_store_) {
        write_name("");
    }
}

void forget_stored_network() {
    write_name("");
}

Radio& open_radio(Storage storage, const Names& /*names*/) {
    static EmulatedRadio radio(storage);
    return radio;
}

}  // namespace ot3::network
