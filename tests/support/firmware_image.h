// Small files with everything that a firmware file for the ESP32-S3 has (ESP-IDF, esp_app_format.h and esp_app_desc.h).
// They are not programs.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "ot3/update/firmware_file.h"
#include "ot3/update/sha256.h"

namespace ot3::test {

using File = std::vector<std::uint8_t>;

inline constexpr std::string_view kVendorsProject = "ot-thermostat-ard-idf";

struct ImageRecipe {
    std::string version = "1.3.0";
    std::string project = "open_thermostat3";
    std::string date = "Dec 29 2026";
    std::string time = "18:20:05";
    std::uint8_t build = 0x11;  ///< all bytes of the program's checksum
    std::uint16_t chip = 9;
    std::uint16_t oldest_chip = 0;
    std::uint16_t newest_chip = 99;
    std::uint16_t oldest_block = 0;
    std::uint16_t newest_block = 199;
    std::uint8_t has_digest = 1;
    File internal = File(400, 0x36);  ///< the second segment
    std::size_t code_bytes = 40000;
    // Faults that the SHA-256 does not show, because it is made afterwards.
    int segments = -1;  ///< another number in the header than there are
    std::uint32_t mapped_shift = 0;
    std::uint8_t sum_change = 0;
};

inline void put(File& file, std::uint32_t number, std::size_t width) {
    for (std::size_t i = 0; i < width; ++i) {
        file.push_back(static_cast<std::uint8_t>(number >> (8 * i)));
    }
}

inline void put(File& file, std::string_view text, std::size_t width) {
    for (std::size_t i = 0; i < width; ++i) {
        file.push_back(i < text.size() ? static_cast<std::uint8_t>(text[i]) : std::uint8_t{0});
    }
}

inline File description_of(const ImageRecipe& recipe) {
    File description;
    put(description, 0xABCD5432, 4);
    put(description, "", 12);
    put(description, recipe.version, 32);
    put(description, recipe.project, 32);
    put(description, recipe.time, 16);
    put(description, recipe.date, 16);
    put(description, "v5.5.6", 32);
    description.insert(description.end(), 32, recipe.build);
    put(description, recipe.oldest_block, 2);
    put(description, recipe.newest_block, 2);
    description.resize(256);
    return description;
}

inline void put_segment(File& file, std::uint32_t address, const File& data, std::uint8_t& sum) {
    constexpr std::uint32_t kPage = 0x10000;
    const bool is_mapped = address >= 0x42000000 || address < 0x3E000000;
    const auto place = static_cast<std::uint32_t>((file.size() + 8) % kPage);
    put(file, is_mapped ? address + place : address, 4);
    put(file, static_cast<std::uint32_t>(data.size()), 4);
    file.insert(file.end(), data.begin(), data.end());
    for (const std::uint8_t byte : data) {
        sum ^= byte;
    }
}

inline void put_digest(File& file) {
    update::Sha256 sha;
    sha.add(file);
    const update::Digest digest = sha.finish();
    file.insert(file.end(), digest.begin(), digest.end());
}

/// Header, three segments (description, code for the internal memory, code that is read through the cache), sums.
inline File make_image(const ImageRecipe& recipe = {}) {
    constexpr int kSegments = 3;
    File file;
    put(file, 0xE9, 1);
    put(file, static_cast<std::uint32_t>(recipe.segments < 0 ? kSegments : recipe.segments), 1);
    put(file, 0x3F02, 2);
    put(file, 0x40374000, 4);
    put(file, 0xEE, 4);
    put(file, recipe.chip, 2);
    put(file, 0, 1);
    put(file, recipe.oldest_chip, 2);
    put(file, recipe.newest_chip, 2);
    put(file, 0, 4);
    file.push_back(recipe.has_digest);

    std::uint8_t sum = 0xEF;
    put_segment(file, 0x3C000000, description_of(recipe), sum);
    put_segment(file, 0x40374000, recipe.internal, sum);
    put_segment(file, 0x42000000 + recipe.mapped_shift, File(recipe.code_bytes, 0x5A), sum);
    file.resize((file.size() / 16 + 1) * 16);
    file.back() = sum ^ recipe.sum_change;
    put_digest(file);
    return file;
}

/// The checks that are possible with the first bytes.
inline update::FileReport check_head(std::span<const std::uint8_t> head, std::size_t file_bytes,
                                     const update::Thermostat& thermostat) {
    update::FileReport report;
    update::check_head(head, file_bytes, thermostat, report);
    return report;
}

/// All checks of a file at once.
inline update::FileReport check_file(std::span<const std::uint8_t> file, const update::Thermostat& thermostat) {
    update::FileCheck check(file, thermostat);
    while (!check.advance(file.size())) {
    }
    return check.report();
}

/// The beginning of a program for the STM32: end of its stack, address of its first instruction.
inline File make_stm32_file(std::uint32_t stack = 0x20005000, std::uint32_t start = 0x08000101) {
    File file;
    put(file, stack, 4);
    put(file, start, 4);
    file.resize(20000, 0x42);
    return file;
}

/// Everything from address 0 of the flash: bootloader, partitions, program.
inline File make_full_image() {
    File file(0x10000, 0xFF);
    std::ranges::copy(File{0xE9, 0x03}, file.begin());
    std::ranges::copy(File{0xAA, 0x50}, file.begin() + 0x8000);
    const File program = make_image();
    file.insert(file.end(), program.begin(), program.end());
    return file;
}

}  // namespace ot3::test
