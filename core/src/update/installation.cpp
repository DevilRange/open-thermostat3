#include "ot3/update/installation.h"

#include <algorithm>

namespace ot3::update {

namespace {

constexpr std::size_t kSectorBytes = 4096;  ///< the flash erases in such parts

}  // namespace

bool write_program(std::span<const std::uint8_t> program, Slots& slots, Pace& pace, Progress& progress) {
    if (!slots.begin()) {
        return false;
    }
    for (std::size_t at = 0; at < program.size(); at += kSectorBytes) {
        if (!slots.write(program.subspan(at, std::min(kSectorBytes, program.size() - at)))) {
            return false;
        }
        progress.note_written(at, program.size());
        pace.give_way();
    }
    return slots.finish();
}

/// The record comes first: a version that starts must find it.
bool choose_other(const FileFacts& next, const Answered& before, Slots& slots, VersionGuard& guard) {
    if (!guard.announce(next, before)) {
        return false;
    }
    if (slots.start_other()) {
        return true;
    }
    guard.withdraw();
    return false;
}

bool go_back(const Answered& before, Slots& slots, VersionGuard& guard) {
    if (guard.is_on_trial()) {
        return guard.end_trial() == Next::Restart;
    }
    FileFacts other;
    if (guard.has_other_failed() || !slots.read_other(other)) {
        return false;
    }
    // The owner wants it, and it has nearly always run here before. So it may start even if that cannot be stored: then
    // only the notice would be missing.
    (void)guard.announce(other, before);
    if (slots.start_other()) {
        return true;
    }
    guard.withdraw();
    return false;
}

}  // namespace ot3::update
