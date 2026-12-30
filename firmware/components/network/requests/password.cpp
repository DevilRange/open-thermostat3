#include "password.h"

#include "cut.h"
#include "ot3/json_text.h"

namespace ot3::network {

namespace {

constexpr unsigned kDigitBits = 4;
constexpr std::string_view kDigits = "0123456789abcdef";

/// The value of a hexadecimal digit.
std::optional<unsigned> value_of(char digit) {
    constexpr unsigned kFirstLetter = 10;
    if (digit >= '0' && digit <= '9') {
        return static_cast<unsigned>(digit - '0');
    }
    if (digit >= 'a' && digit <= 'f') {
        return static_cast<unsigned>(digit - 'a') + kFirstLetter;
    }
    if (digit >= 'A' && digit <= 'F') {
        return static_cast<unsigned>(digit - 'A') + kFirstLetter;
    }
    return std::nullopt;
}

/// Hands characters to the hash in pieces, because each call costs much more than a byte.
class HashInput {
public:
    explicit HashInput(Crypto& crypto) : crypto_(&crypto) {}

    void add(char character) {
        if (size_ == piece_.size()) {
            pass_on();
        }
        const std::span<std::uint8_t> places = piece_;
        places[size_] = static_cast<std::uint8_t>(character);
        ++size_;
    }
    void pass_on() {
        crypto_->add_to_hash(std::span(piece_).first(size_));
        size_ = 0;
    }

private:
    static constexpr std::size_t kPiece = 64;  // one block of SHA-256

    Crypto* crypto_;
    std::array<std::uint8_t, kPiece> piece_{};
    std::size_t size_ = 0;
};

}  // namespace

void write_hex(std::span<const std::uint8_t> bytes, std::span<char> target) {
    constexpr unsigned kDigitMask = 0xF;
    std::size_t place = 0;
    for (const std::uint8_t byte : bytes) {
        target[place] = kDigits[byte >> kDigitBits];
        target[place + 1] = kDigits[byte & kDigitMask];
        place += 2;
    }
}

bool read_hex(std::string_view text, std::span<std::uint8_t> target) {
    if (text.size() != 2 * target.size()) {
        return false;
    }
    for (std::uint8_t& byte : target) {
        const std::optional<unsigned> high = value_of(text[0]);
        const std::optional<unsigned> low = value_of(text[1]);
        if (!high.has_value() || !low.has_value()) {
            return false;
        }
        byte = static_cast<std::uint8_t>((*high << kDigitBits) | *low);
        text.remove_prefix(2);
    }
    return true;
}

bool same_bytes(std::span<const std::uint8_t> left, std::span<const std::uint8_t> right) {
    if (left.size() != right.size()) {
        return false;
    }
    unsigned difference = 0;
    for (std::size_t i = 0; i < left.size(); ++i) {
        difference |= static_cast<unsigned>(left[i]) ^ right[i];
    }
    return difference == 0;
}

std::optional<PasswordHash> read_password_hash(std::string_view text) {
    PasswordHash hash;
    const std::size_t salt_digits = 2 * hash.salt.size();
    if (text.size() != PasswordHash::kTextLength || !read_hex(front_of(text, salt_digits), hash.salt) ||
        !read_hex(rest_after(text, salt_digits), hash.digest)) {
        return std::nullopt;
    }
    return hash;
}

PasswordHash::Text text_of(const PasswordHash& hash) {
    PasswordHash::Text text{};
    write_hex(hash.salt, std::span(text).first<2 * std::tuple_size_v<Salt>>());
    write_hex(hash.digest, std::span(text).last<2 * std::tuple_size_v<Digest>>());
    return text;
}

Digest digest_of(Crypto& crypto, const Salt& salt, std::string_view password) {
    crypto.start_hash();
    crypto.add_to_hash(salt);
    HashInput input(crypto);
    for (const char character : password) {
        input.add(character);
    }
    input.pass_on();
    return crypto.finish_hash();
}

Digest digest_of(Crypto& crypto, const Salt& salt, const JsonValue& password) {
    crypto.start_hash();
    crypto.add_to_hash(salt);
    HashInput input(crypto);
    JsonCharacters characters(password.raw);
    while (const std::optional<char> character = characters.next()) {
        input.add(*character);
    }
    input.pass_on();
    return crypto.finish_hash();
}

PasswordHash new_password_hash(Crypto& crypto, const JsonValue& password) {
    PasswordHash hash;
    crypto.fill_with_random(hash.salt);
    hash.digest = digest_of(crypto, hash.salt, password);
    return hash;
}

std::size_t length_of(const JsonValue& text) {
    std::size_t length = 0;
    JsonCharacters characters(text.raw);
    while (characters.next().has_value()) {
        ++length;
    }
    return length;
}

std::optional<PasswordHash::Text> hash_new_password(Crypto& crypto, std::string_view body,
                                                    const settings::SettingsDeviations& fixes) {
    const JsonBody json{body, settings::reading_with(JsonReading::MissingValuesAllowed, fixes)};
    const JsonValue password = find_member(json, "webAuthPass");
    const bool is_refused = fixes.password_length_checked && length_of(password) > settings::kLongestPassword;
    if (password.type != JsonValue::Type::Text || is_refused) {
        return std::nullopt;
    }
    return text_of(new_password_hash(crypto, password));
}

}  // namespace ot3::network
