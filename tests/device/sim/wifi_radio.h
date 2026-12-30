#pragma once

#include <deque>
#include <optional>
#include <string>

#include "radio.h"

namespace ot3::sim {

/// The Wi-Fi driver with its storage and the router. By itself: a stored network that is never found, as if the router
/// were off.
class WifiRadio final : public network::Radio {
public:
    // For the test
    std::string stored_name = "Router";
    std::string stored_password;
    std::string router;         ///< name of the network that can be found and joined; empty: none, and no event at all
    bool is_protected = false;  ///< that network needs a password
    bool stores = true;         ///< the storage takes a network
    bool answers = false;       ///< the driver reports what happens

    // For the application
    bool start(bool with_setup_network) override;
    void close_setup_network() override {}
    Attempt connect(const network::WifiCredentials& network) override;
    void disconnect() override;
    std::optional<network::RadioEvent> next_event() override;
    bool is_connected() const override { return is_joined_; }
    std::int8_t signal_dbm() const override { return 0; }
    network::Ipv4 setup_address() const override { return {192, 168, 4, 1}; }
    bool search() override;
    std::size_t take_found(std::span<network::SeenNetwork> target) override;
    std::optional<network::WifiCredentials> stored() override;
    bool store(const network::WifiCredentials& network) override;
    void forget() override {
        stored_name.clear();
        stored_password.clear();
    }

private:
    struct Coming {
        network::RadioEvent event;
        double at_ms = 0.0;
    };
    /// Nothing happens at once: the application may ask for the next step in the same pass.
    void tell(const network::RadioEvent& event);

    std::deque<Coming> events_;
    bool is_joined_ = false;
};

}  // namespace ot3::sim
