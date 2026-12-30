#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace ot3::update {

inline constexpr std::size_t kDigestBytes = 32;
using Digest = std::array<std::uint8_t, kDigestBytes>;

/// SHA-256 (FIPS 180-4) of data that comes in pieces.
class Sha256 {
public:
    void add(std::span<const std::uint8_t> data);
    /// The digest of everything added. Ends the calculation: nothing may be added afterwards.
    [[nodiscard]] Digest finish();

private:
    static constexpr std::size_t kBlockBytes = 64;
    static constexpr std::size_t kStateWords = 8;
    static constexpr std::array<std::uint32_t, kStateWords> kInitialState = {
        0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
    };

    void add_byte(std::uint8_t byte);
    void take_block(std::span<const std::uint8_t, kBlockBytes> block);

    std::array<std::uint32_t, kStateWords> state_ = kInitialState;
    std::array<std::uint8_t, kBlockBytes> waiting_{};
    std::size_t waiting_size_ = 0;
    std::uint64_t total_bytes_ = 0;
};

}  // namespace ot3::update
