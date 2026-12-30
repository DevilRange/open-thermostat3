#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "json_printer.h"
#include "short_text.h"

/// The requests of the set-up page, which the unit serves on its own open network (spec 05a, 8.2).
namespace ot3::network {

/// The network that somebody has typed in.
struct WifiCredentials {
    static constexpr std::size_t kLongestName = 32;      // bytes, by the standard; the original cuts at 31
    static constexpr std::size_t kLongestPassword = 64;  // 63 characters, or 64 hexadecimal digits

    ShortText<kLongestName> name;
    ShortText<kLongestPassword> password;  ///< empty: an open network
};

/// Longest body of `/api/configure`: room for the longest name and password with every character as an escape. The
/// original takes less than 256 bytes.
inline constexpr std::size_t kLongestCredentialsBody = 768;

struct CredentialsRequest {
    WifiCredentials credentials;
    std::string_view complaint;  ///< empty: they can be tried
};
[[nodiscard]] CredentialsRequest read_credentials(std::string_view body);
/// The answer of `/api/configure`.
void write_credentials_answer(JsonPrinter& json, std::string_view complaint);

/// One network of a search.
struct SeenNetwork {
    ShortText<WifiCredentials::kLongestName> name;  ///< empty: hidden
    std::int8_t signal_dbm = 0;
    std::uint8_t security = 0;    ///< with the numbers of ESP-IDF, 0 = open
    bool needs_password = false;  ///< one for everybody; false also if that is not certain (decision 63)
};
/// The answer of `/api/scan`.
void write_networks(JsonPrinter& json, std::span<const SeenNetwork> networks);

struct ConnectionState {
    enum class Step : std::uint8_t { Idle, Connecting, Connected, Failed };
    Step step = Step::Idle;
    std::string_view address;    ///< while connected
    std::string_view host_name;  ///< without ".local"
    std::string_view reason;     ///< of a failure
    bool storage_works = true;   ///< if not, the page says that nothing can be kept (B144)
    bool is_kept = true;         ///< if not, the unit will not join this network after a restart
};
/// The answer of `/api/status`.
void write_connection_state(JsonPrinter& json, const ConnectionState& state);

}  // namespace ot3::network
