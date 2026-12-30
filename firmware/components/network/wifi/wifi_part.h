#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <optional>
#include <string_view>

#include "names.h"
#include "ot3/network/network.h"
#include "ot3/network/readings.h"
#include "radio.h"
#include "short_text.h"
#include "wifi.h"

namespace ot3::network {

/// The Wi-Fi with the names of the unit, for the web page, the screen and the web server. Belongs to the main loop.
class WifiPart {
public:
    WifiPart(Radio& radio, const Names& names) : radio_(radio), wifi_(radio), names_(names) {}

    void start(std::uint32_t now_ms);
    /// In every pass of the main loop.
    void pass(std::uint32_t now_ms);

    [[nodiscard]] Wifi& wifi() { return wifi_; }
    [[nodiscard]] const Wifi& wifi() const { return wifi_; }
    [[nodiscard]] const Names& names() const { return names_; }
    /// As text, empty without a connection. Valid until the next pass.
    [[nodiscard]] std::string_view address() const { return address_.view(); }

    /// Of the open network. Nothing: the portal is closed.
    [[nodiscard]] std::optional<Ipv4> setup_address() const;

    /// For the pages. The texts are valid until the next pass.
    void read(WifiReadings& target) const;
    /// For the screen.
    void show(Status& target) const;

    /// From every task. 0 without a connection.
    [[nodiscard]] std::int8_t signal_dbm() const { return radio_.signal_dbm(); }

    /// From every task: true if a request that has arrived at this address of the unit comes from the open network, and
    /// so may only see the set-up portal.
    [[nodiscard]] bool is_from_setup(const Ipv4& local_address) const;

private:
    static constexpr std::size_t kLongestAddress = 15;
    using AddressText = ShortText<kLongestAddress>;
    [[nodiscard]] static AddressText text_of(const Ipv4& address);

    Radio& radio_;
    Wifi wifi_;
    Names names_;
    AddressText address_;
    AddressText setup_address_;  // empty while the portal is closed
    void take_found();

    std::array<std::string_view, Wifi::kMostFound> found_names_{};
    std::array<bool, Wifi::kMostFound> found_need_password_{};
    std::atomic<bool> is_portal_open_ = false;
};

}  // namespace ot3::network
