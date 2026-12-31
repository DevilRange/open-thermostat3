// A whole thermostat for the tests of the update: ESP-IDF's bootloader and slots, our adapter, the logic of core/, and
// versions that work or not.
#pragma once

#include <array>
#include <map>
#include <optional>

#include "firmware_image.h"
#include "memory_storage.h"
#include "ot3/update/early_crashes.h"
#include "ot3/update/version_guard.h"
#include "sim/unit.h"
#include "update_doubles.h"

namespace ot3::test {

/// The settings. Each change is made completely or not at all, and the power can go at it.
class UnitStorage final : public Storage {
public:
    explicit UnitStorage(Flash& flash) : flash_(flash) {}

    [[nodiscard]] std::optional<std::size_t> read(std::string_view key, StoredType type,
                                                  std::span<std::byte> target) override {
        return entries.read(key, type, target);
    }
    [[nodiscard]] bool write(std::string_view key, StoredType type, std::span<const std::byte> content) override;
    void erase(std::string_view key) override;
    [[nodiscard]] Presence look_for(std::string_view key) override { return entries.look_for(key); }

    MemoryStorage entries;

private:
    Flash& flash_;
};

/// How a version behaves when it runs.
enum class Conduct : std::uint8_t {
    Good,
    CrashAtOnce,  ///< before our code has seen anything
    CrashLater,   ///< in the middle of the trial, or by the watchdog
    NoStm32,
    NoWifi,
    NoWeb,
    OwnerGoesBack,  ///< in the middle of the trial
    OwnerRestarts,  ///< the same; its checks are not all true then
    Vendors,        ///< knows nothing of ours, confirms itself after a minute
};

/// Anything may stand in the memory that survives a restart, after a power cut.
inline constexpr std::uint32_t kAfterPowerCut = 0x5A5A5A5A;

/// How a start ended.
enum class End : std::uint8_t { Steady, Restart, Crash };

struct Thermostat3 {
    Unit unit;
    UnitStorage storage{unit.flash};
    std::map<std::uint8_t, Conduct> conducts;  ///< by the build of the version; the others are good
    update::EarlyCrashes::Memory kept_memory{};
    std::optional<update::UpdateRecord> last;  ///< of the last start
    bool can_misread_at_start = false;         ///< impossible on the device, where no other task runs yet
    bool is_reduced = false;                   ///< the last start of ours (design decision 68)
    int starts = 0;

    /// Puts a program into a slot by USB.
    void place(int slot, const File& file) { unit.flash.place(Unit::kSlots.at(static_cast<std::size_t>(slot)), file); }

    /// From the reset until the version runs steadily, restarts or crashes. The power may go anywhere in it.
    End start(bool is_crash);
    /// Starts again and again until a version runs steadily; the power comes back each time.
    void settle(bool is_crash = false);
    /// What the owner does on the page, in the running version. False if it was refused.
    bool install(const File& file);
    bool go_back();
    /// The running version crashes so many times, each time soon after its start.
    void crash_early(int times);

    /// The build of the version that runs, by its description in the flash.
    [[nodiscard]] std::uint8_t running_build();
    [[nodiscard]] update::SlotState running_state();

    void remember();
    void rewind();

private:
    [[nodiscard]] End run_ours(bool is_crash, Conduct conduct);
    [[nodiscard]] update::Next start_guard(update::VersionGuard& guard, const update::FileFacts& running,
                                           std::uint32_t early_crashes);

    std::map<std::string, MemoryStorage::Entry> remembered_entries_;
    int remembered_running_ = 0;
    update::EarlyCrashes::Memory remembered_memory_{};
};

}  // namespace ot3::test
