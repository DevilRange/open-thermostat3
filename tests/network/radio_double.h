#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "radio.h"
#include "wifi.h"

namespace ot3::test {

inline network::WifiCredentials credentials(std::string_view name, std::string_view password) {
    network::WifiCredentials result;
    result.name.add(name);
    result.password.add(password);
    return result;
}

/// The driver: notes what it is asked for. The events come from the test.
class TestRadio final : public network::Radio {
public:
    [[nodiscard]] bool start(bool with_setup_network) override {
        note(with_setup_network ? "start portal" : "start station");
        return starts;
    }
    void close_setup_network() override { note("close portal"); }
    [[nodiscard]] Attempt connect(const network::WifiCredentials& network) override {
        note("connect " + std::string(network.name.view()));
        if (attempt == Attempt::Begun) {
            tried = network.name.view();
        }
        return attempt;
    }
    void disconnect() override { note("disconnect"); }
    [[nodiscard]] std::optional<network::RadioEvent> next_event() override {
        if (event.has_value() && event->kind != network::RadioEvent::Kind::SearchEnded) {
            connected = event->kind == network::RadioEvent::Kind::Addressed;
            proven = connected ? tried : proven;
        }
        return std::exchange(event, std::nullopt);
    }
    [[nodiscard]] bool is_connected() const override { return connected; }
    [[nodiscard]] std::int8_t signal_dbm() const override { return -58; }
    [[nodiscard]] network::Ipv4 setup_address() const override { return portal_address; }
    [[nodiscard]] bool search() override {
        note("search");
        return searches;
    }
    [[nodiscard]] std::size_t take_found(std::span<network::SeenNetwork> target) override {
        const std::size_t count = std::min(around.size(), target.size());
        std::copy_n(around.begin(), count, target.begin());
        return count;
    }
    [[nodiscard]] std::optional<network::WifiCredentials> stored() override { return flash; }
    [[nodiscard]] bool store(const network::WifiCredentials& network) override {
        note("store " + std::string(network.name.view()));
        if (stores) {
            flash = network;
        }
        return stores;
    }
    void forget() override {
        note("forget");
        flash = network::WifiCredentials{};
    }

    /// What was asked for since the last call, with a comma between.
    std::string asked() { return std::exchange(notes_, {}); }

    std::optional<network::WifiCredentials> flash = network::WifiCredentials{};
    std::optional<network::RadioEvent> event;
    std::vector<network::SeenNetwork> around;
    network::Ipv4 portal_address = {192, 168, 4, 1};
    Attempt attempt = Attempt::Begun;
    std::string tried;       ///< name of the network of the last connect()
    std::string proven;      ///< of the last one that gave an address
    bool connected = false;  ///< follows the events; a test changes it alone for an event that got lost
    bool starts = true;
    bool searches = true;
    bool stores = true;

private:
    void note(const std::string& call) { notes_ += (notes_.empty() ? "" : ", ") + call; }

    std::string notes_;
};

/// The Wi-Fi part with its driver and a clock.
struct WifiBench {
    using Kind = network::RadioEvent::Kind;
    static constexpr std::uint32_t kPassMs = 50;

    explicit WifiBench(std::string_view stored = {}, std::uint32_t begins_ms = 5000) : now_ms(begins_ms) {
        radio.flash = credentials(stored, stored.empty() ? "" : "secret-1");
        wifi.start(now_ms);
    }
    void tell(const network::RadioEvent& event) {
        radio.event = event;
        wifi.pass(now_ms);
    }
    void lose(std::uint8_t reason) { tell({.kind = Kind::LinkLost, .reason = reason}); }
    void connect() {
        tell({.kind = Kind::Linked});
        tell({.kind = Kind::Addressed, .address = {192, 0, 2, 7}});
    }
    void wait(std::uint32_t duration_ms) {
        for (std::uint32_t waited = 0; waited < duration_ms; waited += kPassMs) {
            now_ms += kPassMs;
            wifi.pass(now_ms);
        }
    }

    TestRadio radio;
    network::Wifi wifi{radio};
    std::uint32_t now_ms;
};

/// A new unit whose portal tries the network "Home".
struct TryingBench : WifiBench {
    TryingBench() {
        tell({.kind = Kind::Started});
        wifi.try_network(credentials("Home", "secret-1"), now_ms);
        radio.asked();
    }
};

}  // namespace ot3::test
