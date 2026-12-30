#pragma once

#include <cstdint>
#include <span>

#include "ot3/update/firmware_file.h"

namespace ot3::update {

/// What the list of starts ("otadata" of ESP-IDF) says about the program in a slot.
enum class SlotState : std::uint8_t {
    None,       ///< nothing: it was never chosen, or its entry was lost
    New,        ///< chosen, not confirmed. If it runs in this state, the bootloader does not know trial starts
    OnTrial,    ///< runs for the first time; unless it is confirmed, the next start brings the other slot
    Confirmed,  ///< good
    Removed,    ///< did not pass, or was left; the bootloader does not choose it any more
};

/// The two places for a program and the choice which one starts. The device build implements it with ESP-IDF.
class Slots {
public:
    Slots() = default;
    Slots(const Slots&) = delete;
    Slots& operator=(const Slots&) = delete;
    Slots(Slots&&) = delete;
    Slots& operator=(Slots&&) = delete;

    [[nodiscard]] virtual SlotState running_state() = 0;
    [[nodiscard]] virtual SlotState other_state() = 0;
    /// What the program in the other slot says about itself. False if there is none.
    [[nodiscard]] virtual bool read_other(FileFacts& facts) = 0;

    /// Makes sure that the running program starts next, then opens the other slot. From here on its content is lost.
    [[nodiscard]] virtual bool begin() = 0;
    /// Appends to the other slot.
    [[nodiscard]] virtual bool write(std::span<const std::uint8_t> part) = 0;
    /// Reads the slot back and checks it.
    [[nodiscard]] virtual bool finish() = 0;

    /// The next start runs the program of the other slot, on trial. False if it is damaged or if its entry cannot be
    /// read back; then the running one starts next, as before.
    [[nodiscard]] virtual bool start_other() = 0;
    [[nodiscard]] virtual bool confirm_running() = 0;
    /// The next start runs the program of the other slot, and the running one is not chosen again. False if the other
    /// one is damaged; then nothing has changed.
    [[nodiscard]] virtual bool leave_running() = 0;

protected:
    ~Slots() = default;
};

}  // namespace ot3::update
