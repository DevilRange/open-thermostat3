#pragma once

#include <mbedtls/sha256.h>

#include "password.h"

namespace ot3::network {

/// Random numbers of the chip and SHA-256 of mbedTLS.
class WebCrypto final : public Crypto {
public:
    WebCrypto() { mbedtls_sha256_init(&hash_); }

    void fill_with_random(std::span<std::uint8_t> target) override;
    void start_hash() override;
    void add_to_hash(std::span<const std::uint8_t> piece) override;
    [[nodiscard]] Digest finish_hash() override;

private:
    mbedtls_sha256_context hash_{};
};

}  // namespace ot3::network
