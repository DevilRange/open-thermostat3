#include "ot3/update/file_refusal.h"

#include <algorithm>
#include <array>

namespace ot3::update {

namespace {

constexpr int kBadRequest = 400;
constexpr int kTooLarge = 413;

struct Words {
    std::string_view code;
    std::string_view text;        ///< up to the place of a value, if there is one
    std::string_view text_after;  ///< behind the value
};

/// In the order of FileFault.
constexpr std::array<Words, static_cast<std::size_t>(FileFault::Unit) + 1> kWords = {
    {
        {"", "", ""},
        {"size", "File exceeds ", " MB."},
        {"stm32", "This file is for the STM32 co-processor. It belongs in the section “STM32 co-processor” below.", ""},
        {"packed", "This file is compressed. Unpack it first.", ""},
        {"full", "This is the full image for the USB cable. Take the file whose name ends in -update.bin.", ""},
        {"notfw", "This is not a firmware file.", ""},
        {"chip", "This file is for a different chip.", ""},
        {"project", "This file is for another device (", ")."},
        {"nosum", "This file has no checksum and cannot be verified.", ""},
        {"cut", "The file is incomplete. Download it again.", ""},
        {"damaged", "The file is damaged. Download it again.", ""},
        {"unit", "This vendor file was not made for this thermostat; heating would not start with it.", ""},
    },
};

using Text = FixedText<FileRefusal::kTextBytes>;

/// There is room for the longest of these texts, see the test.
void add(Text& text, std::string_view addition) {
    (void)text.append(addition);
}

/// Megabytes with one decimal, rounded: "3.8".
void add_megabytes(Text& text, std::size_t bytes) {
    constexpr std::size_t kMegabyte = std::size_t{1024} * 1024;
    constexpr std::size_t kTen = 10;
    constexpr std::size_t kMost = 99;
    const std::size_t tenths = std::min(((bytes * kTen) + (kMegabyte / 2)) / kMegabyte, kMost);
    const std::array<char, 3> number = {
        static_cast<char>('0' + (tenths / kTen)),
        '.',
        static_cast<char>('0' + (tenths % kTen)),
    };
    add(text, {number.data(), number.size()});
}

constexpr std::string_view kNothingChanged = " Nothing was changed.";

}  // namespace

FileRefusal refusal_of(const FileReport& report, std::size_t slot_bytes) {
    const Words& words = kWords.at(static_cast<std::size_t>(report.fault));
    FileRefusal refusal{.code = words.code, .http_status = kBadRequest};
    add(refusal.text, words.text);
    if (report.fault == FileFault::Size) {
        refusal.http_status = kTooLarge;
        add_megabytes(refusal.text, slot_bytes);
    } else if (report.fault == FileFault::Project) {
        add(refusal.text, report.facts.project.view());
    }
    add(refusal.text, words.text_after);
    add(refusal.text, kNothingChanged);
    return refusal;
}

FileRefusal refusal_of(ChipFileFault fault) {
    FileRefusal refusal{.code = "other", .http_status = kBadRequest};
    if (fault == ChipFileFault::Esp32) {
        refusal.code = "esp32";
        add(refusal.text, "This file is for the thermostat itself. It belongs in “Install from a file” above.");
    } else {
        add(refusal.text, "This is not a file for the STM32 co-processor.");
    }
    add(refusal.text, kNothingChanged);
    return refusal;
}

}  // namespace ot3::update
