#include "wifi_radio.h"

#include <esp_attr.h>
#include <esp_log.h>
#include <nvs.h>

#include <algorithm>
#include <array>
#include <string_view>

#include "cut.h"

namespace ot3::network {

namespace {

constexpr const char* kTag = "wifi";  // also that of ESP-IDF's library, which writes too much at INFO
constexpr const char* kLinkTag = "wifi-link";
constexpr const char* kLibraryArea = "nvs.net80211";  // where ESP-IDF's Wi-Fi library keeps its settings

/// For the log; the unit goes on without the Wi-Fi.
bool works(const char* step, esp_err_t result) {
    if (result != ESP_OK) {
        ESP_LOGE(kTag, "%s: %s", step, esp_err_to_name(result));
    }
    return result == ESP_OK;
}

/// While it lives the driver says only what is wrong: at INFO it prints the addresses of both networks whenever the
/// mode is set, and the unit's number is in them. Its lines about a connection stay.
class QuietDriver {
public:
    QuietDriver() { esp_log_level_set(kTag, ESP_LOG_WARN); }
    ~QuietDriver() { esp_log_level_set(kTag, before_); }
    QuietDriver(const QuietDriver&) = delete;
    QuietDriver& operator=(const QuietDriver&) = delete;
    QuietDriver(QuietDriver&&) = delete;
    QuietDriver& operator=(QuietDriver&&) = delete;

private:
    esp_log_level_t before_ = esp_log_level_get(kTag);
};

/// False for a company network, which wants a user name too, and for every kind that is not known.
bool has_common_password(wifi_auth_mode_t kind) {
    constexpr std::array kKinds = {
        WIFI_AUTH_WEP,      WIFI_AUTH_WPA_PSK,       WIFI_AUTH_WPA2_PSK,     WIFI_AUTH_WPA_WPA2_PSK,
        WIFI_AUTH_WPA3_PSK, WIFI_AUTH_WPA2_WPA3_PSK, WIFI_AUTH_WPA3_EXT_PSK, WIFI_AUTH_WPA3_EXT_PSK_MIXED_MODE,
    };
    return std::ranges::find(kKinds, kind) != kKinds.end();
}

/// Fields of the driver without a zero at the end if they are full.
void write_field(std::string_view text, std::span<std::uint8_t> field) {
    std::ranges::copy(front_of(text, field.size()), field.begin());
}
template <std::size_t kLongest>
void read_field(std::span<const std::uint8_t> field, ShortText<kLongest>& target) {
    const auto length = static_cast<std::size_t>(std::ranges::find(field, std::uint8_t{0}) - field.begin());
    const void* const begin = field.data();
    target.add({static_cast<const char*>(begin), length});
}

/// The driver takes the data of the station and of the set-up network in one union.
wifi_sta_config_t& station_in(wifi_config_t& config) {
    return config.sta;  // NOLINT(cppcoreguidelines-pro-type-union-access): WIFI_IF_STA goes with this member
}
wifi_ap_config_t& setup_network_in(wifi_config_t& config) {
    return config.ap;  // NOLINT(cppcoreguidelines-pro-type-union-access): WIFI_IF_AP goes with this member
}

wifi_config_t station_config(const WifiCredentials& network) {
    wifi_config_t config{};  // every channel and every access point with this name
    write_field(network.name.view(), station_in(config).ssid);
    write_field(network.password.view(), station_in(config).password);
    return config;
}

/// Looks into the storage of ESP-IDF's Wi-Fi library itself: esp_wifi_get_config() tells only what is in memory. Names
/// and sizes were read in the library of ESP-IDF 5.5.5.
bool is_in_storage(const WifiCredentials& network) {
    constexpr std::size_t kLengthSize = 4;
    std::array<char, kLengthSize + WifiCredentials::kLongestName> name{};
    std::array<char, WifiCredentials::kLongestPassword + 1> password{};
    std::size_t name_size = name.size();
    std::size_t password_size = password.size();
    nvs_handle_t area = 0;
    if (!works("look at the storage", nvs_open(kLibraryArea, NVS_READONLY, &area))) {
        return false;
    }
    const bool is_there = works("stored name", nvs_get_blob(area, "sta.ssid", name.data(), &name_size)) &&
                          works("stored password", nvs_get_blob(area, "sta.pswd", password.data(), &password_size));
    nvs_close(area);
    const auto holds = [](std::span<const char> field, std::string_view text) {
        return text.size() <= field.size() && std::ranges::equal(field.first(text.size()), text) &&
               std::ranges::all_of(field.subspan(text.size()), [](char rest) { return rest == 0; });
    };
    return is_there && holds(std::span(name).subspan(kLengthSize), network.name.view()) &&
           holds(password, network.password.view());
}

}  // namespace

WifiRadio::WifiRadio(Storage storage, const Names& names)
    : names_(names),
      events_(xQueueCreateStatic(kMostEvents, sizeof(RadioEvent), event_memory_.data(), &event_control_)),
      is_open_(open_driver(storage) && listen()) {}

/// The order of the original (spec 05e, section 8).
bool WifiRadio::open_driver(Storage storage) {
    if (!works("network library", esp_netif_init()) || !works("events", esp_event_loop_create_default())) {
        return false;
    }
    station_ = esp_netif_create_default_wifi_sta();
    esp_netif_t* const setup = esp_netif_create_default_wifi_ap();
    if (station_ == nullptr || setup == nullptr) {
        ESP_LOGE(kTag, "no memory for the interfaces");
        return false;
    }
    std::array<char, Names::kLongest + 1> host{};
    std::ranges::copy(names_.host.view(), host.begin());
    static_cast<void>(works("host name", esp_netif_set_hostname(station_, host.data())));
    static_cast<void>(works("host name", esp_netif_set_hostname(setup, host.data())));

    wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    config.nvs_enable = storage == Storage::NoFlash ? 0 : 1;
    return works("driver", esp_wifi_init(&config)) && works("power saving", esp_wifi_set_ps(WIFI_PS_MIN_MODEM));
}

bool WifiRadio::listen() {
    return works("Wi-Fi events", esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, take_wifi_event, this)) &&
           works("address events", esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, take_address_event, this));
}

/// Open, as the original's: it is there to type in the password of the real network.
bool WifiRadio::describe_setup_network() const {
    constexpr std::uint8_t kMostPhones = 4;
    wifi_config_t config{};
    wifi_ap_config_t& network = setup_network_in(config);
    write_field(names_.host.view(), network.ssid);
    network.ssid_len = static_cast<std::uint8_t>(names_.host.view().size());
    network.authmode = WIFI_AUTH_OPEN;
    network.max_connection = kMostPhones;
    return works("set-up network", esp_wifi_set_config(WIFI_IF_AP, &config));
}

bool WifiRadio::start(bool with_setup_network) {
    const QuietDriver quiet;
    return is_open_ && works("storage", esp_wifi_set_storage(WIFI_STORAGE_RAM)) &&  // only store() writes
           works("mode", esp_wifi_set_mode(with_setup_network ? WIFI_MODE_APSTA : WIFI_MODE_STA)) &&
           (!with_setup_network || describe_setup_network()) && works("start", esp_wifi_start());
}

void WifiRadio::close_setup_network() {
    const QuietDriver quiet;
    static_cast<void>(works("end of the set-up network", esp_wifi_set_mode(WIFI_MODE_STA)));
}

Radio::Attempt WifiRadio::connect(const WifiCredentials& network) {
    wifi_config_t config = station_config(network);
    const esp_err_t taken = esp_wifi_set_config(WIFI_IF_STA, &config);
    if (taken == ESP_ERR_WIFI_PASSWORD || taken == ESP_ERR_WIFI_SSID) {
        return Attempt::Unusable;
    }
    return works("data", taken) && works("connect", esp_wifi_connect()) ? Attempt::Begun : Attempt::Refused;
}

void WifiRadio::disconnect() {
    static_cast<void>(works("disconnect", esp_wifi_disconnect()));
}

void WifiRadio::tell(const RadioEvent& event) {
    if (xQueueSend(events_, &event, 0) != pdTRUE) {
        ESP_LOGW(kTag, "an event is lost");  // Wifi tries again after a while without events
    }
}

std::optional<RadioEvent> WifiRadio::next_event() {
    RadioEvent event;
    return xQueueReceive(events_, &event, 0) == pdTRUE ? std::optional(event) : std::nullopt;
}

void WifiRadio::take_wifi_event(void* self, esp_event_base_t /*base*/, std::int32_t id, void* data) {
    WifiRadio& radio = *static_cast<WifiRadio*>(self);
    switch (id) {
        case WIFI_EVENT_STA_START:
            radio.tell({.kind = RadioEvent::Kind::Started});
            break;
        case WIFI_EVENT_STA_CONNECTED:
            radio.tell({.kind = RadioEvent::Kind::Linked});
            break;
        case WIFI_EVENT_STA_DISCONNECTED: {
            const std::uint8_t reason = static_cast<const wifi_event_sta_disconnected_t*>(data)->reason;
            ESP_LOGI(kLinkTag, "no link, reason %u", static_cast<unsigned>(reason));
            radio.tell({.kind = RadioEvent::Kind::LinkLost, .reason = reason});
            break;
        }
        case WIFI_EVENT_SCAN_DONE:
            radio.tell({
                .kind = RadioEvent::Kind::SearchEnded,
                .worked = static_cast<const wifi_event_sta_scan_done_t*>(data)->status == 0,
            });
            break;
        default:
            break;
    }
}

void WifiRadio::take_address_event(void* self, esp_event_base_t /*base*/, std::int32_t id, void* data) {
    WifiRadio& radio = *static_cast<WifiRadio*>(self);
    if (id == IP_EVENT_STA_GOT_IP) {
        const esp_ip4_addr_t& address = static_cast<const ip_event_got_ip_t*>(data)->ip_info.ip;
        radio.tell({
            .kind = RadioEvent::Kind::Addressed,
            .address =
                {
                    esp_ip4_addr1(&address),
                    esp_ip4_addr2(&address),
                    esp_ip4_addr3(&address),
                    esp_ip4_addr4(&address),
                },
        });
    } else if (id == IP_EVENT_STA_LOST_IP) {
        radio.tell({.kind = RadioEvent::Kind::AddressLost});
    }
}

bool WifiRadio::is_connected() const {
    wifi_ap_record_t router{};
    esp_netif_ip_info_t addresses{};
    return esp_wifi_sta_get_ap_info(&router) == ESP_OK && esp_netif_get_ip_info(station_, &addresses) == ESP_OK &&
           addresses.ip.addr != 0;
}

std::int8_t WifiRadio::signal_dbm() const {
    wifi_ap_record_t router{};
    return esp_wifi_sta_get_ap_info(&router) == ESP_OK ? router.rssi : std::int8_t{0};
}

bool WifiRadio::search() {
    return works("search", esp_wifi_scan_start(nullptr, false));
}

std::size_t WifiRadio::take_found(std::span<SeenNetwork> target) {
    constexpr std::size_t kMostRecords = 20;
    EXT_RAM_BSS_ATTR static std::array<wifi_ap_record_t, kMostRecords> records;
    auto count = static_cast<std::uint16_t>(std::min(target.size(), records.size()));
    if (!works("result of the search", esp_wifi_scan_get_ap_records(&count, records.data()))) {
        static_cast<void>(esp_wifi_clear_ap_list());  // otherwise its memory is lost
        return 0;
    }
    std::ranges::transform(std::span(records).first(count), target.begin(), [](const wifi_ap_record_t& record) {
        SeenNetwork network;
        network.signal_dbm = record.rssi;
        network.security = static_cast<std::uint8_t>(record.authmode);
        network.needs_password = has_common_password(record.authmode);
        read_field(record.ssid, network.name);
        return network;
    });
    return count;
}

std::optional<WifiCredentials> WifiRadio::stored() {
    wifi_config_t config{};
    if (!is_open_ || !works("stored network", esp_wifi_get_config(WIFI_IF_STA, &config))) {
        return std::nullopt;
    }
    WifiCredentials network;
    read_field(station_in(config).ssid, network.name);
    read_field(station_in(config).password, network.password);
    return network;
}

/// The library writes nothing and answers ESP_OK if the data are those that it has in memory, and after connect() they
/// are (github.com/espressif/esp-idf/issues/19703). So its memory gets another listen interval first; it counts only
/// with WIFI_PS_MAX_MODEM, which is not used here. Not 3: the library puts that in place of 0. One field that differs
/// is enough for it to write all of them, also when this is tried again.
bool WifiRadio::store(const WifiCredentials& network) {
    constexpr std::uint16_t kOtherInterval = 4;
    wifi_config_t other = station_config(network);
    station_in(other).listen_interval = kOtherInterval;
    wifi_config_t config = station_config(network);
    const bool is_taken = works("prepare to store", esp_wifi_set_config(WIFI_IF_STA, &other)) &&
                          works("storage", esp_wifi_set_storage(WIFI_STORAGE_FLASH)) &&
                          works("store", esp_wifi_set_config(WIFI_IF_STA, &config));
    static_cast<void>(works("storage", esp_wifi_set_storage(WIFI_STORAGE_RAM)));
    if (is_taken && !is_in_storage(network)) {
        ESP_LOGE(kTag, "the network was not stored");
        return false;
    }
    return is_taken;
}

void WifiRadio::forget() {
    static_cast<void>(works("forget", esp_wifi_restore()));
}

/// The library finds an empty area at its next start, as in a new unit.
void WifiRadio::forget_without_driver() {
    nvs_handle_t area = 0;
    if (works("forget", nvs_open(kLibraryArea, NVS_READWRITE, &area))) {
        static_cast<void>(works("forget", nvs_erase_all(area)) && works("forget", nvs_commit(area)));
        nvs_close(area);
    }
}

}  // namespace ot3::network
