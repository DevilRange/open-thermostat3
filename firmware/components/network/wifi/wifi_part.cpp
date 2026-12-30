#include "wifi_part.h"

#include <algorithm>
#include <span>

namespace ot3::network {

WifiPart::AddressText WifiPart::text_of(const Ipv4& address) {
    AddressText text;
    std::string_view before;
    for (const std::uint8_t number : address) {
        text.add(before).add(number_text(std::uint32_t{number}).view());
        before = ".";
    }
    return text;
}

void WifiPart::start(std::uint32_t now_ms) {
    wifi_.start(now_ms);
    pass(now_ms);
}

void WifiPart::pass(std::uint32_t now_ms) {
    wifi_.pass(now_ms);
    const std::optional<Ipv4> address = wifi_.address();
    address_ = address.has_value() ? text_of(*address) : AddressText{};
    setup_address_ = wifi_.is_portal_open() ? text_of(radio_.setup_address()) : AddressText{};
    is_portal_open_ = wifi_.is_portal_open();
    take_found();
}

void WifiPart::take_found() {
    const std::span<const SeenNetwork> found = wifi_.found();
    std::ranges::transform(found, found_names_.begin(), [](const SeenNetwork& network) { return network.name.view(); });
    std::ranges::transform(found, found_need_password_.begin(), [found](const SeenNetwork& network) {
        return std::ranges::all_of(found, [&network](const SeenNetwork& other) {
            return other.needs_password || other.name.view() != network.name.view();
        });
    });
}

void WifiPart::read(WifiReadings& target) const {
    const std::optional<WifiCredentials>& network = wifi_.network();
    target = {
        .name = network.has_value() ? network->name.view() : std::string_view(),
        .signal_dbm = radio_.signal_dbm(),
        .address = address_.view(),
        .host_name = names_.host.view(),
        .setup_name = names_.host.view(),
        .in_setup = wifi_.is_portal_open(),
        .connected = !address_.view().empty(),
        .is_kept = wifi_.keeping() != Wifi::Keeping::Failed,
    };
}

void WifiPart::show(Status& target) const {
    const std::optional<WifiCredentials>& network = wifi_.network();
    target.station_address = address_.view();
    target.trouble = wifi_.trouble();
    target.setup_address = setup_address_.view();
    target.stored_name = network.has_value() ? std::optional(network->name.view()) : std::nullopt;
    switch (wifi_.keeping()) {
        case Wifi::Keeping::Stored:
            target.keeping = Status::Keeping::Stored;
            break;
        case Wifi::Keeping::Storing:
            target.keeping = Status::Keeping::Storing;
            break;
        case Wifi::Keeping::Failed:
            target.keeping = Status::Keeping::Failed;
            break;
    }
    switch (wifi_.search()) {
        case Wifi::Search::None:
            target.scan = Status::Scan::None;
            break;
        case Wifi::Search::Running:
            target.scan = Status::Scan::Running;
            break;
        case Wifi::Search::Done:
            target.scan = Status::Scan::Done;
            break;
    }
    target.found = std::span(found_names_).first(wifi_.found().size());
    target.needs_password = std::span(found_need_password_).first(wifi_.found().size());
}

std::optional<Ipv4> WifiPart::setup_address() const {
    return wifi_.is_portal_open() ? std::optional(radio_.setup_address()) : std::nullopt;
}

bool WifiPart::is_from_setup(const Ipv4& local_address) const {
    return is_portal_open_ && local_address == radio_.setup_address();
}

}  // namespace ot3::network
