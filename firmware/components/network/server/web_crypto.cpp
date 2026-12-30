#include "web_crypto.h"

#include <esp_random.h>

namespace ot3::network {

// None of the functions can fail with a context in internal memory: ESP-IDF calculates without allocating.

void WebCrypto::fill_with_random(std::span<std::uint8_t> target) {
    esp_fill_random(target.data(), target.size());
}

void WebCrypto::start_hash() {
    static_cast<void>(mbedtls_sha256_starts(&hash_, 0));  // 0: SHA-256, not SHA-224
}

void WebCrypto::add_to_hash(std::span<const std::uint8_t> piece) {
    static_cast<void>(mbedtls_sha256_update(&hash_, piece.data(), piece.size()));
}

Digest WebCrypto::finish_hash() {
    Digest digest{};
    static_cast<void>(mbedtls_sha256_finish(&hash_, digest.data()));
    return digest;
}

}  // namespace ot3::network
