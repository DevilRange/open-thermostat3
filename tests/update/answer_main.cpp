// What a thermostat would answer to a firmware file (F08, section 3), without a thermostat.
// Usage: update_answer FILE [NUMBER]
// NUMBER: the unit's number, 12 hex digits, first byte of the MAC address first. Only the vendor's files need it.
// Exit code 0: accepted, 1: refused, 2: wrong call. A slot of the flash cut out of a backup is a file too.
#include <charconv>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ot3/update/file_refusal.h"
#include "ot3/update/firmware_file.h"

namespace {

using namespace ot3::update;

constexpr std::size_t kSlotBytes = 0x3D0000;

std::optional<UnitNumber> number_in(std::string_view digits) {
    constexpr int kHex = 16;
    UnitNumber number{};
    if (digits.size() != 2 * number.size()) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < number.size(); ++i) {
        const std::string_view byte = digits.substr(2 * i, 2);
        if (std::from_chars(byte.data(), byte.data() + byte.size(), number.at(i), kHex).ptr != byte.data() + 2) {
            return std::nullopt;
        }
    }
    return number;
}

void print(const char* name, std::string_view value) {
    std::printf("%-10s%.*s\n", name, static_cast<int>(value.size()), value.data());
}

}  // namespace

int main(int count, char** arguments) {
    const std::vector<std::string> words(arguments, arguments + count);
    const std::optional<UnitNumber> number = words.size() == 3 ? number_in(words[2]) : UnitNumber{};
    if (words.size() < 2 || words.size() > 3 || !number.has_value()) {
        std::puts("Usage: update_answer FILE [NUMBER]   NUMBER: 12 hex digits, needed for the vendor's files");
        return 2;
    }
    const Thermostat thermostat{
        .slot_bytes = kSlotBytes,
        .chip = {.value = 2},  // revision 0.2 and eFuse block 1.3, as the first ESP32-S3 that were sold
        .efuse_block = {.value = 103},
        .number = *number,
    };
    std::ifstream stream(words[1], std::ios::binary);
    if (!stream) {
        std::puts("cannot read the file");
        return 2;
    }
    const std::string content{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    const std::vector<std::uint8_t> file(content.begin(), content.end());

    FileCheck check(file, thermostat);
    while (!check.advance(file.size())) {
    }
    const FileReport& report = check.report();
    print("project", report.facts.project.view());
    print("version", report.facts.version.view());
    print("built", report.facts.built.view());
    if (report.fault == FileFault::None) {
        std::printf("%-10s%zu bytes, %zu more behind it\n", "program", report.facts.size,
                    file.size() - report.facts.size);
        std::puts("accepted");
        return 0;
    }
    const FileRefusal refusal = refusal_of(report, kSlotBytes);
    std::printf("refused   %.*s: %.*s\n", static_cast<int>(refusal.code.size()), refusal.code.data(),
                static_cast<int>(refusal.text.view().size()), refusal.text.view().data());
    return 1;
}
