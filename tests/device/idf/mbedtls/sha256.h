#pragma once
// Declared only, see esp_http_server.h.
#include <cstddef>
#include <cstdint>
struct mbedtls_sha256_context {
    std::uint32_t state[27];
};
void mbedtls_sha256_init(mbedtls_sha256_context* context);
int mbedtls_sha256_starts(mbedtls_sha256_context* context, int is_224);
int mbedtls_sha256_update(mbedtls_sha256_context* context, const unsigned char* data, std::size_t length);
int mbedtls_sha256_finish(mbedtls_sha256_context* context, unsigned char* digest);
