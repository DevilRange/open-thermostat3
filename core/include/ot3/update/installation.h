#pragma once

#include <cstdint>
#include <span>

#include "ot3/update/reception.h"
#include "ot3/update/slots.h"
#include "ot3/update/version_guard.h"

namespace ot3::update {

/// Writes a checked program into the other slot (F08, section 4, points 7 and 8). False if the flash refuses: the
/// running version stays, only the one before it is lost.
[[nodiscard]] bool write_program(std::span<const std::uint8_t> program, Slots& slots, Pace& pace, Progress& progress);

/// Chooses the program in the other slot for the next start, which is its trial (point 9). next: what it says about
/// itself. False if the flash refuses.
[[nodiscard]] bool choose_other(const FileFacts& next, const Answered& before, Slots& slots, VersionGuard& guard);

/// Chooses the version in the other slot for the next start. It is on trial then, unless this ends a trial of the
/// running one. False if there is none that can start.
[[nodiscard]] bool go_back(const Answered& before, Slots& slots, VersionGuard& guard);

}  // namespace ot3::update
