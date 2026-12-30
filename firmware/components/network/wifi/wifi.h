#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "ot3/network/network.h"
#include "portal_requests.h"
#include "radio.h"

namespace ot3::network {

/// Decides when to connect, to search and to open or close the set-up portal (spec 05a, section 8; decisions 44, 49
/// and 50). Belongs to the main loop. Nothing in here ever restarts the unit: the heating does not need the Wi-Fi.
class Wifi {
public:
    explicit Wifi(Radio& radio) : radio_(radio) {}
    Wifi(const Wifi&) = delete;
    Wifi(Wifi&&) = delete;
    Wifi& operator=(const Wifi&) = delete;
    Wifi& operator=(Wifi&&) = delete;
    ~Wifi() = default;

    /// Connects to the stored network. Without one, or if it cannot be read, the portal opens.
    void start(std::uint32_t now_ms);
    /// In every pass of the main loop: takes what the driver tells, and does what is due.
    void pass(std::uint32_t now_ms);

    /// Nothing: there is no connection.
    [[nodiscard]] std::optional<Ipv4> address() const {
        return link_ == Link::Up ? std::optional(address_) : std::nullopt;
    }
    /// Named when two attempts in a row have ended the same way, until the unit has joined the network.
    [[nodiscard]] WifiTrouble trouble() const {
        return !is_portal_open_ && last_end_ == end_before_ ? last_end_ : WifiTrouble::None;
    }
    [[nodiscard]] bool is_portal_open() const { return is_portal_open_; }
    /// The network to connect to. Without a name there is none; nothing: it could not be read.
    [[nodiscard]] const std::optional<WifiCredentials>& network() const { return network_; }

    static constexpr std::size_t kMostFound = 20;
    enum class Search : std::uint8_t {
        None,  ///< none has ended yet, or the last one failed
        Running,
        Done,
    };
    /// Looks for networks. An attempt to connect that is going on is stopped for it and repeated afterwards. False: not
    /// now, because the portal tries a network. A search that is running already counts.
    [[nodiscard]] bool start_search(std::uint32_t now_ms);
    [[nodiscard]] Search search() const { return search_; }
    /// Of the last search that has worked, the best one first.
    [[nodiscard]] std::span<const SeenNetwork> found() const { return std::span(found_).first(found_count_); }

    // The set-up portal.

    /// Tries this network, instead of one that is being tried. It is stored when it has given an address (B149). With
    /// the data of a connection that could not be stored, it only stores again.
    void try_network(const WifiCredentials& wanted, std::uint32_t now_ms);
    /// The page has shown the result.
    void end_portal(std::uint32_t now_ms);
    [[nodiscard]] ConnectionState::Step step() const { return step_; }
    /// Why it failed, for the page; empty: not known.
    [[nodiscard]] std::string_view failure() const { return failure_; }

    // Screen, page and console. The caller restarts the unit afterwards.

    /// Whether the network that was entered last is in the storage. While it is being stored, the unit must not
    /// restart.
    enum class Keeping : std::uint8_t { Stored, Storing, Failed };
    [[nodiscard]] Keeping keeping() const { return keeping_; }

    /// Stores this network without trying it.
    void replace_network(const WifiCredentials& wanted, std::uint32_t now_ms);
    void forget_network(std::uint32_t now_ms);

private:
    enum class Link : std::uint8_t {
        Down,
        Trying,
        Linked,  ///< without an address
        Up,
    };

    void take(const RadioEvent& event, std::uint32_t now_ms);
    [[nodiscard]] bool wants_connection() const;
    void take_link(std::uint32_t now_ms);
    void take_loss(std::uint8_t reason, std::uint32_t now_ms);
    void note_end(WifiTrouble end);
    void take_address(const Ipv4& address, std::uint32_t now_ms);
    void take_search(bool worked);
    void give_up(std::string_view reason, std::uint32_t now_ms);
    void leave(std::uint32_t now_ms);
    /// Does what is next while there is no link: store, search, connect.
    void go_on(std::uint32_t now_ms);
    void choose(const WifiCredentials& network);
    void connect(std::uint32_t now_ms);
    void begin_to_store(std::uint32_t now_ms);
    void drop_storing();
    void store(std::uint32_t now_ms);
    void watch_portal(std::uint32_t now_ms);
    /// Does what an event should have led to.
    void take_silence(std::uint32_t now_ms);

    Radio& radio_;
    std::optional<WifiCredentials> network_ = WifiCredentials{};
    bool is_started_ = false;
    Link link_ = Link::Down;
    Ipv4 address_{};
    WifiTrouble last_end_ = WifiTrouble::None;  ///< of the last attempt
    WifiTrouble end_before_ = WifiTrouble::None;
    std::uint32_t last_ms_ = 0;  ///< of an event, an attempt or a look at the connection

    bool is_asked_ = false;    ///< the driver has begun to join network_ at least once
    bool is_leaving_ = false;  ///< disconnect() was called, its event is still to come
    std::uint32_t leaving_ms_ = 0;

    Search search_ = Search::None;
    bool search_waits_ = false;
    std::uint32_t search_ms_ = 0;
    std::array<SeenNetwork, kMostFound> found_{};
    std::size_t found_count_ = 0;

    Keeping keeping_ = Keeping::Stored;
    unsigned store_tries_ = 0;
    std::uint32_t store_ms_ = 0;  ///< of the last try

    bool is_portal_open_ = false;
    ConnectionState::Step step_ = ConnectionState::Step::Idle;
    std::string_view failure_;
    std::uint32_t step_ms_ = 0;            ///< when the step began
    std::optional<std::uint32_t> end_ms_;  ///< when the page has said that it is done
};

}  // namespace ot3::network
