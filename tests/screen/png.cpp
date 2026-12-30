#include "png.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace ot3::screen_test {
namespace {

constexpr std::uint32_t kLargestBlock = 0xFFFF;  // of a deflate block without compression

void append_big_endian(std::string& out, std::uint32_t value) {
    for (const unsigned shift : {24U, 16U, 8U, 0U}) {
        out += static_cast<char>((value >> shift) & 0xFFU);
    }
}

std::uint32_t crc32(std::string_view data) {
    std::uint32_t crc = 0xFFFFFFFFU;
    for (const char c : data) {
        crc ^= static_cast<std::uint8_t>(c);
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1U) ^ ((crc & 1U) != 0U ? 0xEDB88320U : 0U);
        }
    }
    return ~crc;
}

std::uint32_t adler32(std::string_view data) {
    constexpr std::uint32_t kPrime = 65521;
    std::uint32_t a = 1;
    std::uint32_t b = 0;
    for (const char c : data) {
        a = (a + static_cast<std::uint8_t>(c)) % kPrime;
        b = (b + a) % kPrime;
    }
    return (b << 16U) | a;
}

void append_chunk(std::string& out, const std::string& type, const std::string& data) {
    append_big_endian(out, static_cast<std::uint32_t>(data.size()));
    out += type + data;
    append_big_endian(out, crc32(type + data));
}

std::string stored_zlib(std::string_view data) {
    std::string out = "\x78\x01";
    const std::uint32_t checksum = adler32(data);
    while (!data.empty()) {
        const auto size = static_cast<std::uint32_t>(std::min<std::size_t>(data.size(), kLargestBlock));
        out += static_cast<char>(size == data.size() ? 1 : 0);
        for (const std::uint32_t field : {size, ~size}) {
            out += static_cast<char>(field & 0xFFU);
            out += static_cast<char>((field >> 8U) & 0xFFU);
        }
        out += data.substr(0, size);
        data.remove_prefix(size);
    }
    append_big_endian(out, checksum);
    return out;
}

}  // namespace

Rgb spread(lv_color_t color) {
    constexpr int kFull = 255;
    constexpr int kFiveBits = 31;
    constexpr int kSixBits = 63;
    return {.red = LV_COLOR_GET_R(color) * kFull / kFiveBits,
            .green = LV_COLOR_GET_G(color) * kFull / kSixBits,
            .blue = LV_COLOR_GET_B(color) * kFull / kFiveBits};
}

void write_png(const std::filesystem::path& path, const std::vector<lv_color_t>& pixels, int size) {
    std::string rows;
    const auto width = static_cast<std::size_t>(size);
    for (std::size_t i = 0; i < pixels.size(); ++i) {
        if (i % width == 0) {
            rows += '\0';  // no filter
        }
        const Rgb color = spread(pixels[i]);
        rows += {static_cast<char>(color.red), static_cast<char>(color.green), static_cast<char>(color.blue)};
    }
    std::string header;
    append_big_endian(header, static_cast<std::uint32_t>(size));
    append_big_endian(header, static_cast<std::uint32_t>(size));
    header += {8, 2, 0, 0, 0};  // 8 bit, RGB

    std::string out = "\x89PNG\r\n\x1a\n";
    append_chunk(out, "IHDR", header);
    append_chunk(out, "IDAT", stored_zlib(rows));
    append_chunk(out, "IEND", "");
    std::ofstream file(path, std::ios::binary);
    file.write(out.data(), static_cast<std::streamsize>(out.size()));
    if (!file.flush()) {
        throw std::runtime_error("cannot write " + path.string());
    }
}

}  // namespace ot3::screen_test
