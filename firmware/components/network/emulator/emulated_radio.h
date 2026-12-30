#pragma once

#include <esp_eth.h>
#include <esp_event.h>

#include <atomic>
#include <cstdint>
#include <optional>

#include "ot3/network/unit.h"
#include "radio.h"

namespace ot3::network {

/// Plays the Wi-Fi with the emulator's Ethernet card, so that everything behind the driver runs as on the unit. Every
/// network can be joined but "Nowhere"; the password "wrong-password" is refused. Without a stored one it is
/// "Emulated"; if the storage cannot be used, there is none (B144). The open network of the portal is the same card.
///
/// If "Unsteady" is stored at the start, the cable goes out and in 100 times, as with a router that restarts again and
/// again. The free memory is written to the console every time (B150).
class EmulatedRadio final : public Radio {
public:
    explicit EmulatedRadio(Storage storage);

    [[nodiscard]] bool start(bool with_setup_network) override;
    // EMPTY(on purpose): the emulator has no radio.
    void close_setup_network() override {}
    [[nodiscard]] Attempt connect(const WifiCredentials& network) override;
    void disconnect() override;
    [[nodiscard]] std::optional<RadioEvent> next_event() override;
    [[nodiscard]] bool is_connected() const override { return is_up_; }
    [[nodiscard]] std::int8_t signal_dbm() const override;
    [[nodiscard]] Ipv4 setup_address() const override { return address_.load(); }
    [[nodiscard]] bool search() override;
    [[nodiscard]] std::size_t take_found(std::span<SeenNetwork> target) override;
    [[nodiscard]] std::optional<WifiCredentials> stored() override;
    [[nodiscard]] bool store(const WifiCredentials& network) override;
    void forget() override;

private:
    [[nodiscard]] std::optional<RadioEvent> go_down();
    void tell(eth_event_t event);
    static void take_address(void* self, esp_event_base_t base, std::int32_t id, void* data);

    bool can_store_;
    std::atomic<Ipv4> address_;  // of the card; written by the task of the event loop
    std::optional<RadioEvent> next_;
    bool waits_for_address_ = false;
    std::atomic<bool> is_up_ = false;
    esp_eth_handle_t card_ = nullptr;
    bool is_cable_out_ = false;
    bool is_unsteady_ = false;
    int losses_ = 0;
    std::uint32_t up_ms_ = 0;
};

}  // namespace ot3::network
