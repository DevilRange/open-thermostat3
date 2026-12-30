#include <cstdint>

/// A function in the chip's ROM: the usual CRC-32.
extern "C" std::uint32_t esp_rom_crc32_le(std::uint32_t crc, const std::uint8_t* bytes, std::uint32_t size) {
    constexpr std::uint32_t kPolynomial = 0xEDB88320;
    constexpr int kBitsPerByte = 8;
    crc = ~crc;
    for (std::uint32_t i = 0; i < size; ++i) {
        crc ^= bytes[i];
        for (int bit = 0; bit < kBitsPerByte; ++bit) {
            crc = (crc >> 1U) ^ ((crc & 1U) != 0 ? kPolynomial : 0U);
        }
    }
    return ~crc;
}
