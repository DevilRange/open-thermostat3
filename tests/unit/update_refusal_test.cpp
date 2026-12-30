// The answers to a file that is not taken (F08, sections 2.3 and 3), and the checksum behind them.
#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "ot3/update/file_refusal.h"
#include "ot3/update/sha256.h"

namespace ot3::update {
namespace {

constexpr std::size_t kSlot = 3997696;

std::string answer(const FileRefusal& refusal) {
    return std::to_string(refusal.http_status) + " " + std::string(refusal.code) + ": " +
           std::string(refusal.text.view());
}

std::string answer(FileFault fault, std::string_view project = "", std::size_t slot_bytes = kSlot) {
    FileReport report{.fault = fault, .facts = {}};
    REQUIRE(report.facts.project.append(project));
    return answer(refusal_of(report, slot_bytes));
}

TEST_CASE("refused file: the texts of the document") {
    CHECK(answer(FileFault::Size) == "413 size: File exceeds 3.8 MB. Nothing was changed.");
    CHECK(answer(FileFault::Stm32) ==
          "400 stm32: This file is for the STM32 co-processor. It belongs in the section “STM32 co-processor” below. "
          "Nothing was changed.");
    CHECK(answer(FileFault::Packed) == "400 packed: This file is compressed. Unpack it first. Nothing was changed.");
    CHECK(answer(FileFault::Full) ==
          "400 full: This is the full image for the USB cable. Take the file whose name ends in -update.bin. Nothing "
          "was changed.");
    CHECK(answer(FileFault::NotFirmware) == "400 notfw: This is not a firmware file. Nothing was changed.");
    CHECK(answer(FileFault::Chip) == "400 chip: This file is for a different chip. Nothing was changed.");
    CHECK(answer(FileFault::Project, "smart-lamp") ==
          "400 project: This file is for another device (smart-lamp). Nothing was changed.");
    CHECK(answer(FileFault::NoSum) ==
          "400 nosum: This file has no checksum and cannot be verified. Nothing was changed.");
    CHECK(answer(FileFault::Cut) == "400 cut: The file is incomplete. Download it again. Nothing was changed.");
    CHECK(answer(FileFault::Damaged) == "400 damaged: The file is damaged. Download it again. Nothing was changed.");
    CHECK(answer(FileFault::Unit) ==
          "400 unit: This vendor file was not made for this thermostat; heating would not start with it. Nothing was "
          "changed.");
    CHECK(answer(refusal_of(ChipFileFault::Esp32)) ==
          "400 esp32: This file is for the thermostat itself. It belongs in “Install from a file” above. Nothing was "
          "changed.");
    CHECK(answer(refusal_of(ChipFileFault::Other)) ==
          "400 other: This is not a file for the STM32 co-processor. Nothing was changed.");
}

TEST_CASE("refused file: a smaller limit is named as it is, and the longest name has room") {
    CHECK(answer(FileFault::Size, "", 0x360000) == "413 size: File exceeds 3.4 MB. Nothing was changed.");
    CHECK(answer(FileFault::Size, "", 0x8000000) == "413 size: File exceeds 9.9 MB. Nothing was changed.");
    CHECK(answer(FileFault::Project, std::string(32, 'x')).ends_with("x). Nothing was changed."));
}

std::string hex(const Digest& digest) {
    std::string text;
    for (const std::uint8_t byte : digest) {
        text += "0123456789abcdef"[byte / 16];
        text += "0123456789abcdef"[byte % 16];
    }
    return text;
}

std::string sha256(std::string_view text, std::size_t piece) {
    const std::vector<std::uint8_t> bytes(text.begin(), text.end());
    std::span<const std::uint8_t> rest(bytes);
    Sha256 sha;
    while (!rest.empty()) {
        sha.add(rest.first(std::min(piece, rest.size())));
        rest = rest.subspan(std::min(piece, rest.size()));
    }
    return hex(sha.finish());
}

TEST_CASE("a short text takes an addition as a whole or not at all") {
    FixedText<4> text;
    CHECK(text.append("abc"));
    CHECK_FALSE(text.append("de"));
    CHECK(text.view() == "abc");
    CHECK(text.append("d"));
    CHECK_FALSE(text.append("e"));
    CHECK(text.view() == "abcd");
}

TEST_CASE("SHA-256: the examples of FIPS 180-4 and of NIST, in pieces of any size") {
    const std::string million(1000000, 'a');
    for (const std::size_t piece : {1U, 3U, 63U, 64U, 65U, 1000000U}) {
        CAPTURE(piece);
        CHECK(sha256("", piece) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
        CHECK(sha256("abc", piece) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
        CHECK(sha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", piece) ==
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
        CHECK(sha256(million, piece) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    }
}

}  // namespace
}  // namespace ot3::update
