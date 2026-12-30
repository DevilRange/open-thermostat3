#include "sim/wifi_radio.h"

#include <utility>

#include "sim/kernel.h"

namespace ot3::sim {

using network::RadioEvent;
using Kind = network::RadioEvent::Kind;

void WifiRadio::tell(const RadioEvent& event) {
    constexpr double kTakesMs = 300;
    events_.push_back({.event = event, .at_ms = Kernel::current().now_ms() + kTakesMs});
}

bool WifiRadio::start(bool /*with_setup_network*/) {
    if (answers) {
        tell({.kind = Kind::Started});
    }
    return true;
}

network::Radio::Attempt WifiRadio::connect(const network::WifiCredentials& network) {
    constexpr std::uint8_t kNotFound = 201;
    if (!answers) {
        return Attempt::Begun;
    }
    is_joined_ = network.name.view() == router;
    if (is_joined_) {
        tell({.kind = Kind::Linked});
        tell({.kind = Kind::Addressed, .address = {192, 0, 2, 7}});
    } else {
        tell({.kind = Kind::LinkLost, .reason = kNotFound});
    }
    return Attempt::Begun;
}

void WifiRadio::disconnect() {
    constexpr std::uint8_t kOwnLeaving = 8;
    if (std::exchange(is_joined_, false)) {
        tell({.kind = Kind::LinkLost, .reason = kOwnLeaving});
    }
}

std::optional<RadioEvent> WifiRadio::next_event() {
    if (events_.empty() || events_.front().at_ms > Kernel::current().now_ms()) {
        return std::nullopt;
    }
    const RadioEvent event = events_.front().event;
    events_.pop_front();
    return event;
}

bool WifiRadio::search() {
    if (answers) {
        tell({.kind = Kind::SearchEnded, .worked = true});
    }
    return answers;
}

std::size_t WifiRadio::take_found(std::span<network::SeenNetwork> target) {
    if (router.empty() || target.empty()) {
        return 0;
    }
    target.front() = {};
    target.front().name.add(router);
    target.front().needs_password = is_protected;
    return 1;
}

std::optional<network::WifiCredentials> WifiRadio::stored() {
    network::WifiCredentials network;
    network.name.add(stored_name);
    network.password.add(stored_password);
    return network;
}

bool WifiRadio::store(const network::WifiCredentials& network) {
    Kernel::current().record("wifi_store", {{"name", std::string(network.name.view())}, {"worked", stores ? 1 : 0}});
    if (stores) {
        stored_name = network.name.view();
        stored_password = network.password.view();
    }
    return stores;
}

}  // namespace ot3::sim
