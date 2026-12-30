#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "ot3/board/pinned.h"
#include "ot3/legionella_run.h"

namespace ot3::app {

/// Settings of the clock (specs/05a, section 9). An empty server stands for the default one in its place.
struct TimeSettings {
    static constexpr std::size_t kServers = 3;
    static constexpr std::size_t kMaxText = 64;
    using Text = std::array<char, kMaxText>;  ///< ends with a zero

    Text zone{"CET-1CEST,M3.5.0,M10.5.0/3"};  ///< POSIX rule
    std::array<Text, kServers> servers{};

    friend bool operator==(const TimeSettings&, const TimeSettings&) = default;
};

/// Sets the clock from the network. A server named by the router comes first, then the three of the settings.
class TimeService : private board::Pinned {
public:
    /// Without connect() the clock goes on as the last start has left it.
    void start(const TimeSettings& settings);
    /// Can be called before there is a network.
    void connect();
    /// Takes over changed settings. Without a change nothing happens.
    void change(const TimeSettings& settings);

    /// Local time; not valid before the first answer of a server.
    [[nodiscard]] static control::LocalTime now();
    /// Seconds since 1970, or since the start as long as the clock is not set.
    [[nodiscard]] static std::uint32_t unix_time_s();

    static constexpr std::size_t kTextSize = 20;
    /// "2026-01-14 18:24:00", written into `buffer`; empty while the time is not valid.
    [[nodiscard]] static std::string_view text(std::array<char, kTextSize>& buffer);
    /// The same for another moment.
    [[nodiscard]] static std::string_view text(std::array<char, kTextSize>& buffer, std::int64_t unix_s);

private:
    void apply_zone() const;
    void start_client();

    bool has_network_ = false;
    TimeSettings settings_;  // the network library keeps pointers to the names
};

}  // namespace ot3::app
