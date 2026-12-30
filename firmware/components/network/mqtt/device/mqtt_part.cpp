#include "mqtt_part.h"

#include <esp_app_desc.h>
#include <esp_attr.h>
#include <esp_log.h>
#include <esp_mac.h>

#include <array>
#include <atomic>
#include <optional>

#include "client.h"
#include "commands.h"
#include "esp_connection.h"
#include "note.h"
#include "ot3/board/time.h"
#include "web_crypto.h"

namespace ot3::network {

namespace {

constexpr std::string_view kProjectName = "Open Thermostat 3";  // decision 15: only the origin is ours
constexpr std::string_view kProjectAddress = {};

mqtt::Origin origin() {
    return {.name = kProjectName, .url = kProjectAddress, .version = std::data(esp_app_get_description()->version)};
}

/// Lives in the external memory. Tasks share a part of it without a lock, but they only load and store there.
class MqttPart {
public:
    MqttPart(Unit& unit, const mqtt::DeviceId& id, ClientMemory& memory, std::span<char> incoming)
        : commands_(unit, crypto_, id, incoming),
          connection_(commands_),
          client_(unit, connection_, {.id = id, .origin = origin()}, memory) {}

    void pass(const NetworkState& network) {
        client_.pass(board::now_ms(), network);
        connection_.return_to_watch();
    }
    [[nodiscard]] MqttStatus status() const { return client_.status(); }

private:
    WebCrypto crypto_;
    Commands commands_;
    EspConnection connection_;
    MqttClient client_;
};

/// Nothing until start_mqtt() is through.
std::atomic<MqttPart*>& part() {
    static std::atomic<MqttPart*> pointer = nullptr;
    return pointer;
}

}  // namespace

void note_mqtt(std::string_view what, std::string_view detail) {
    ESP_LOGW("mqtt", "%.*s%.*s", static_cast<int>(what.size()), what.data(), static_cast<int>(detail.size()),
             detail.data());
}

void start_mqtt(Unit& unit) {
    EXT_RAM_BSS_ATTR static ClientMemory memory;
    EXT_RAM_BSS_ATTR static std::array<char, mqtt::kLongestIncoming> incoming;
    EXT_RAM_BSS_ATTR static std::optional<MqttPart> instance;
    mqtt::MacAddress address{};
    if (esp_read_mac(address.data(), ESP_MAC_WIFI_STA) != ESP_OK) {
        // With another number Home Assistant would show a second thermostat.
        note_mqtt("off, because the number of the unit cannot be read");
        return;
    }
    part() = &instance.emplace(unit, mqtt::DeviceId(address), memory, incoming);
}

void pass_mqtt(const NetworkState& network) {
    if (MqttPart* const mqtt = part(); mqtt != nullptr) {
        mqtt->pass(network);
    }
}

MqttStatus mqtt_status() {
    const MqttPart* const mqtt = part();
    return mqtt == nullptr ? MqttStatus() : mqtt->status();
}

}  // namespace ot3::network
