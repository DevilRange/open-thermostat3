// The two versions that most stories are about.
#pragma once

#include <doctest/doctest.h>

#include "sim/thermostat.h"

namespace ot3::test {

inline constexpr std::uint8_t kOld = 0x22;
inline constexpr std::uint8_t kNew = 0x33;

inline File version(std::string_view name, std::uint8_t build, std::size_t code_bytes) {
    return make_image(
        {.version = std::string(name), .build = build, .internal = File(40, build), .code_bytes = code_bytes});
}
inline const File& old_file() {
    static const File file = version("1.2.0", kOld, 3000);
    return file;
}
inline const File& new_file() {
    static const File file = version("1.3.0", kNew, 8000);
    return file;
}

/// The old version runs, installed by USB on an empty list of starts.
inline void prepare(Thermostat3& thermostat) {
    thermostat.place(0, old_file());
    thermostat.settle();
    REQUIRE(thermostat.running_build() == kOld);
    REQUIRE(thermostat.running_state() == update::SlotState::Confirmed);
    thermostat.remember();
    thermostat.rewind();
}

/// The old version came as an update itself, so the bootloader has shown how it starts a new one.
inline void prepare_by_update(Thermostat3& thermostat) {
    thermostat.place(0, version("1.1.0", 0x11, 3000));
    thermostat.settle();
    const bool is_installed = thermostat.install(old_file());
    REQUIRE(is_installed);
    thermostat.settle();
    REQUIRE(thermostat.running_build() == kOld);
    REQUIRE(thermostat.running_state() == update::SlotState::Confirmed);
    thermostat.remember();
    thermostat.rewind();
}

}  // namespace ot3::test
