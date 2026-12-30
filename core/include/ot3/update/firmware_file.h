#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "ot3/required.h"
#include "ot3/update/fixed_text.h"
#include "ot3/update/sha256.h"

namespace ot3::update {

/// The checks of a file for the thermostat (F08, sections 2.3 and 3), in their order. The first that fails counts.
enum class FileFault : std::uint8_t {
    None,
    Size,
    Stm32,
    Packed,
    Full,
    NotFirmware,
    Chip,
    Project,
    NoSum,
    Cut,
    Damaged,
    Unit,
};

/// A revision burnt into the chip, as major * 100 + minor. A file names the oldest and the newest one it runs on.
struct Revision {
    std::uint16_t value = 0;
    bool newest_counts = true;  ///< false: the chip says that newer revisions stay compatible
};

/// The number of a unit: the chip's default address from its eFuse, first byte of the address first.
inline constexpr std::size_t kUnitNumberBytes = 6;
using UnitNumber = std::array<std::uint8_t, kUnitNumberBytes>;

/// What a file has to fit.
struct Thermostat {
    Required<std::size_t> slot_bytes;
    Revision chip;
    Revision efuse_block;
    UnitNumber number{};  ///< all zero: not known, then no file of the vendor is taken
    /// The name that a program of ours has to have. Builds for the emulator have another one, and a thermostat refuses
    /// them.
    std::string_view project = "open_thermostat3";
};

/// What a file says about itself. Texts hold printable ASCII only; any other character is a '?'.
struct FileFacts {
    static constexpr std::size_t kTextBytes = 32;
    static constexpr std::size_t kBuiltBytes = 33;

    FixedText<kTextBytes> version;
    FixedText<kTextBytes> project;
    FixedText<kBuiltBytes> built;  ///< "2026-12-29 18:20"; if the compiler wrote it in another way, its own words
    Digest build{};                ///< checksum of the program, the same for the same build
    std::size_t size = 0;          ///< the firmware itself; the file may be longer. 0 until its length is checked
    bool is_vendors = false;
};

struct FileReport {
    FileFault fault = FileFault::None;
    FileFacts facts{};  ///< filled in as far as the checks came; the project's name also for FileFault::Project
};

/// So many bytes at the beginning decide everything up to FileFault::NoSum.
inline constexpr std::size_t kHeadBytes = std::size_t{33} * 1024;

/// The checks up to FileFault::NoSum, for a file that is still arriving. head: its first kHeadBytes, or all of it.
void check_head(std::span<const std::uint8_t> head, std::size_t file_bytes, const Thermostat& thermostat,
                FileReport& report);

/// So many bytes at the beginning hold what a program says about itself.
inline constexpr std::size_t kDescribedBytes = 288;

/// What the program in a slot says about itself; nothing is checked but that it is one. Leaves `size` at 0.
[[nodiscard]] bool read_facts(std::span<const std::uint8_t> head, FileFacts& facts);

/// All checks of a complete file, in steps, because the checksum of some megabytes takes time that others need too.
/// The file must stay as it is until the end.
class FileCheck {
public:
    FileCheck(std::span<const std::uint8_t> file, const Thermostat& thermostat);

    /// Looks at up to `most_bytes` more. True when it is finished.
    [[nodiscard]] bool advance(std::size_t most_bytes);
    /// Counts only when it is finished.
    [[nodiscard]] const FileReport& report() const { return report_; }

private:
    void look_for_number(std::size_t from, std::size_t to);
    void finish();

    std::span<const std::uint8_t> file_;
    UnitNumber number_;
    FileReport report_;
    std::size_t done_ = 0;       ///< so many bytes are in both sums
    std::size_t digest_at_ = 0;  ///< end of what goes into them; 0 if a check has failed before
    Sha256 digest_;
    std::uint8_t sum_ = 0;           ///< the simple checksum of ESP-IDF: 0 at the end if it is right
    std::size_t numbers_found_ = 0;  ///< places for the number of a unit, in a file of the vendor
    bool is_own_number_ = false;     ///< the last one holds the number of this unit
};

/// What is wrong with a file for the STM32 (F08, section 2.3).
enum class ChipFileFault : std::uint8_t { None, Esp32, Other };

[[nodiscard]] ChipFileFault check_chip_file(std::span<const std::uint8_t> file);

}  // namespace ot3::update
