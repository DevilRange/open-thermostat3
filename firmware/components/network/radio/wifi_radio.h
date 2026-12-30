#pragma once

#include <esp_event.h>
#include <esp_netif.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <array>

#include "names.h"
#include "ot3/board/pinned.h"
#include "ot3/network/unit.h"
#include "radio.h"

namespace ot3::network {

/// The Wi-Fi of the ESP32-S3.
class WifiRadio final : public Radio, private board::Pinned {
public:
    WifiRadio(Storage storage, const Names& names);

    [[nodiscard]] bool start(bool with_setup_network) override;
    void close_setup_network() override;
    [[nodiscard]] Attempt connect(const WifiCredentials& network) override;
    void disconnect() override;
    [[nodiscard]] std::optional<RadioEvent> next_event() override;
    [[nodiscard]] bool is_connected() const override;
    [[nodiscard]] std::int8_t signal_dbm() const override;
    [[nodiscard]] Ipv4 setup_address() const override { return kSetupAddress; }
    [[nodiscard]] bool search() override;
    [[nodiscard]] std::size_t take_found(std::span<SeenNetwork> target) override;
    [[nodiscard]] std::optional<WifiCredentials> stored() override;
    [[nodiscard]] bool store(const WifiCredentials& network) override;
    void forget() override;
    /// The same, in a start that never opens the driver.
    static void forget_without_driver();

private:
    static constexpr std::size_t kMostEvents = 16;
    static constexpr Ipv4 kSetupAddress = {192, 168, 4, 1};  // of ESP-IDF

    [[nodiscard]] bool open_driver(Storage storage);
    [[nodiscard]] bool listen();
    [[nodiscard]] bool describe_setup_network() const;
    void tell(const RadioEvent& event);
    // In the task of the event loop. `self`: the radio.
    static void take_wifi_event(void* self, esp_event_base_t base, std::int32_t id, void* data);
    static void take_address_event(void* self, esp_event_base_t base, std::int32_t id, void* data);

    Names names_;
    std::array<std::uint8_t, kMostEvents * sizeof(RadioEvent)> event_memory_{};
    StaticQueue_t event_control_{};
    QueueHandle_t events_;
    esp_netif_t* station_ = nullptr;
    bool is_open_;
};

}  // namespace ot3::network
