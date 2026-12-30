// For test_rules.py: what our update page says about files. Reads the length of a file in a line of its own, then the
// file, again and again. Answers with the number of the fault and the size of the firmware.
#include <array>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "ot3/update/firmware_file.h"

int main() {
    constexpr ot3::update::Thermostat kThermostat = {
        .slot_bytes = 0x3D0000,
        .chip = {.value = 3},
        .efuse_block = {.value = 0},
        .number = {0x10, 0x20, 0x30, 0x40, 0x50, 0x60},
    };
    std::string line;
    while (std::getline(std::cin, line)) {
        std::vector<char> text(std::stoul(line));
        std::cin.read(text.data(), static_cast<std::streamsize>(text.size()));
        const std::vector<std::uint8_t> file(text.begin(), text.end());
        ot3::update::FileCheck check(file, kThermostat);
        while (!check.advance(file.size() + 1)) {
        }
        std::cout << static_cast<int>(check.report().fault) << ' ' << check.report().facts.size << std::endl;
    }
    return 0;
}
