#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "portal_requests.h"
#include "short_text.h"

/// The Wi-Fi driver, as the part that decides (wifi.h) sees it.
namespace ot3::network {

inline constexpr std::size_t kIpv4Length = 4;
using Ipv4 = std::array<std::uint8_t, kIpv4Length>;

/// What the driver tells. It comes in a task of the driver and is handed over in the main loop.
struct RadioEvent {
    enum class Kind : std::uint8_t {
        Started,      ///< from now on connect() and search() work
        Linked,       ///< the router has taken us; an address is still missing
        LinkLost,     ///< also after every attempt that has failed
        Addressed,    ///< the connection can be used
        AddressLost,  ///< the link is still there
        SearchEnded,
    };
    Kind kind = Kind::Started;
    std::uint8_t reason = 0;  ///< of LinkLost: the number of ESP-IDF
    bool worked = false;      ///< of SearchEnded
    Ipv4 address{};           ///< of Addressed
};

/// Every function returns at once; results come as events. Called by the main loop only.
class Radio {
public:
    Radio(const Radio&) = delete;
    Radio(Radio&&) = delete;
    Radio& operator=(const Radio&) = delete;
    Radio& operator=(Radio&&) = delete;

    /// Station, with or without the open network of the set-up portal beside it. False: did not work, may be repeated.
    [[nodiscard]] virtual bool start(bool with_setup_network) = 0;
    /// Ends the open network. A connection of the station stays.
    virtual void close_setup_network() = 0;

    enum class Attempt : std::uint8_t {
        Begun,
        Refused,   ///< by the driver, for now: there will be no event
        Unusable,  ///< no network can have this name or password
    };
    /// One attempt. Nothing is stored.
    [[nodiscard]] virtual Attempt connect(const WifiCredentials& network) = 0;
    /// Ends the link or the attempt; LinkLost follows if there was one.
    virtual void disconnect() = 0;

    /// What has happened since the last call, the oldest first.
    [[nodiscard]] virtual std::optional<RadioEvent> next_event() = 0;

    /// Whether link and address are there according to the driver itself: an event can get lost (B151).
    [[nodiscard]] virtual bool is_connected() const = 0;
    /// Strength of the router's signal; 0 without a link. Every task may ask.
    [[nodiscard]] virtual std::int8_t signal_dbm() const = 0;
    /// The address of the unit in its own open network.
    [[nodiscard]] virtual Ipv4 setup_address() const = 0;

    [[nodiscard]] virtual bool search() = 0;
    /// The result, the best one first. Returns how many there are. Once for every search that has worked.
    [[nodiscard]] virtual std::size_t take_found(std::span<SeenNetwork> target) = 0;

    /// The stored network, with an empty name if there is none. Nothing: it cannot be read.
    [[nodiscard]] virtual std::optional<WifiCredentials> stored() = 0;
    /// Not during an attempt. True only if the network was found in the storage afterwards.
    [[nodiscard]] virtual bool store(const WifiCredentials& network) = 0;
    /// Deletes the stored network.
    virtual void forget() = 0;

protected:
    Radio() = default;
    ~Radio() = default;
};

}  // namespace ot3::network
