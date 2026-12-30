#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "ot3/json_reader.h"
#include "ot3/settings_config.h"

/// The password of the web page and its hash (spec 03a, 4.4 `webAuthHash`).
namespace ot3::network {

inline constexpr std::size_t kDigestLength = 32;
using Digest = std::array<std::uint8_t, kDigestLength>;
inline constexpr std::size_t kSaltLength = 16;
using Salt = std::array<std::uint8_t, kSaltLength>;

/// Random numbers and SHA-256 of the unit. Belongs to the task of the web server.
class Crypto {
public:
    Crypto(const Crypto&) = delete;
    Crypto(Crypto&&) = delete;
    Crypto& operator=(const Crypto&) = delete;
    Crypto& operator=(Crypto&&) = delete;

    virtual void fill_with_random(std::span<std::uint8_t> target) = 0;

    // One hash at a time: start, any number of pieces, finish.
    virtual void start_hash() = 0;
    virtual void add_to_hash(std::span<const std::uint8_t> piece) = 0;
    [[nodiscard]] virtual Digest finish_hash() = 0;

protected:
    Crypto() = default;
    ~Crypto() = default;
};

/// Two hexadecimal digits for each byte, small letters.
void write_hex(std::span<const std::uint8_t> bytes, std::span<char> target);
/// False if the text has another length or other characters; capital letters are allowed.
[[nodiscard]] bool read_hex(std::string_view text, std::span<std::uint8_t> target);

/// True if both are the same. Takes equally long for every difference, so that nobody can guess byte by byte.
[[nodiscard]] bool same_bytes(std::span<const std::uint8_t> left, std::span<const std::uint8_t> right);

/// What is stored in place of the password.
struct PasswordHash {
    static constexpr std::size_t kTextLength = 2 * (std::tuple_size_v<Salt> + std::tuple_size_v<Digest>);
    using Text = std::array<char, kTextLength>;

    Salt salt{};
    Digest digest{};

    friend bool operator==(const PasswordHash&, const PasswordHash&) = default;
};
/// Nothing if the text is not exactly 96 hexadecimal digits.
[[nodiscard]] std::optional<PasswordHash> read_password_hash(std::string_view text);
[[nodiscard]] PasswordHash::Text text_of(const PasswordHash& hash);

/// SHA-256 of salt and password. `password` as plain text, or as JSON text with escapes that are resolved.
[[nodiscard]] Digest digest_of(Crypto& crypto, const Salt& salt, std::string_view password);
[[nodiscard]] Digest digest_of(Crypto& crypto, const Salt& salt, const JsonValue& password);

/// With a new salt.
[[nodiscard]] PasswordHash new_password_hash(Crypto& crypto, const JsonValue& password);

/// The hash of `webAuthPass` in the body of `/save-config` or in a `config` message of MQTT. Nothing if there is none
/// or if it is refused. Takes some ms: not in the main loop. There, settings::store_password_hash() stores it after
/// settings::save_config(); the web server notices by itself and ends all sessions.
[[nodiscard]] std::optional<PasswordHash::Text> hash_new_password(Crypto& crypto, std::string_view body,
                                                                  const settings::SettingsDeviations& fixes);

/// Bytes of the text in a JSON value, escapes resolved.
[[nodiscard]] std::size_t length_of(const JsonValue& text);

}  // namespace ot3::network
