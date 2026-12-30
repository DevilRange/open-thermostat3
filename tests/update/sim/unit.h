// A thermostat as ESP-IDF sees it: flash, partitions, revisions of the chip. The bootloader's choice of a slot and
// everything about slots and "otadata" is ESP-IDF's own code.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>

#include "sim/flash.h"

namespace ot3::test {

/// Thrown by esp_restart().
struct Restart {};

struct Unit {
    static constexpr std::size_t kOtaData = 0xE000;
    static constexpr std::array<std::size_t, 2> kSlots = {0x10000, 0x3E0000};
    static constexpr std::size_t kSlotBytes = 0x3D0000;

    Unit();
    ~Unit();
    Unit(const Unit&) = delete;
    Unit& operator=(const Unit&) = delete;
    Unit(Unit&&) = delete;
    Unit& operator=(Unit&&) = delete;

    /// The bootloader's work after a reset. Returns the slot it starts, or nothing if no program can be started.
    std::optional<int> start();
    /// The slot whose program runs now.
    [[nodiscard]] int running() const { return running_; }
    void set_running(int slot);

    Flash flash;
    unsigned chip_revision = 2;
    unsigned block_revision = 103;
    bool has_old_bootloader = false;  ///< one that knows no trial starts

    /// Reads through a mapping by the running version. From the one with the number `misread` on, a bit is wrong, as it
    /// can happen with ESP-IDF up to 5.5.5 if another task writes to the flash. It ends with the next pause or restart,
    /// or after `most_misreads`.
    std::size_t mapped_reads = 0;
    std::optional<std::size_t> misread;
    std::size_t most_misreads = 1;
    int pauses_with_misreads = 0;  ///< so many pauses they outlast
    void end_misreads();
    bool is_front_misread = false;  ///< the first byte, else one in the middle

    /// As long as it lives, no other task runs that could write to the flash, so every read is right.
    class Alone {
    public:
        explicit Alone(Unit& unit) : unit_(unit), reads_(unit.mapped_reads), misread_(unit.misread) {
            unit.misread.reset();
        }
        ~Alone() {
            unit_.mapped_reads = reads_;
            unit_.misread = misread_;
        }
        Alone(const Alone&) = delete;
        Alone& operator=(const Alone&) = delete;
        Alone(Alone&&) = delete;
        Alone& operator=(Alone&&) = delete;

    private:
        Unit& unit_;
        std::size_t reads_;
        std::optional<std::size_t> misread_;
    };

private:
    [[nodiscard]] std::optional<int> choose();

    int running_ = 0;
};

/// ESP-IDF's check of a slot, as in esp_ota_end() and esp_ota_set_boot_partition().
[[nodiscard]] bool idf_accepts(int slot);

}  // namespace ot3::test
