#pragma once

#include <bitset>
#include <cstdint>
#include <optional>
#include <span>

#include "nvs_storage.h"
#include "ot3/network/unit.h"
#include "ot3/ot_capability.h"
#include "ot3/settings.h"
#include "ot3/settings_storage.h"
#include "ot3/settings_watch.h"

namespace ot3::app {

/// The settings and their storage. Belongs to the main loop. If the storage cannot be opened, the unit works with the
/// defaults, saves nothing and erases only on demand (docs/design-decisions.md, 44).
class SettingsPart {
public:
    SettingsPart(settings::Settings& values, std::span<char> text_buffer)
        : values_(values), storage_(text_buffer), ours_(text_buffer) {}

    /// Gets the flash ready for everything that is stored in it. Before all other parts.
    void start_flash();
    /// Opens the storage and reads. If the flash or the storage fails, both are tried once more after 100 ms. If nobody
    /// has ever heated with this thermostat, the PID gets its start values.
    void load();
    /// The same from load() until the next start, so every task may ask.
    [[nodiscard]] network::Storage storage() const { return state_; }
    [[nodiscard]] bool is_stored() const { return state_ == network::Storage::Works; }

    /// In every pass: what has to happen after changes since the last pass. `learned_curve_given`: see settings::Watch.
    [[nodiscard]] settings::Notice take_changes(bool learned_curve_given = false);
    void save_if_due(std::uint32_t now_ms);
    /// Before a restart, so that the changes of the last seconds are kept (B21).
    void save_now();
    /// Directly before the restart into the vendor's version, after save_now() (F08, section 9): nothing of ours stays.
    void remove_ours();
    /// What the link has learned about the boiler (specs/02, 4.7).
    [[nodiscard]] link::CapabilityRecord capabilities();
    void set_capabilities(const link::CapabilityRecord& record);
    /// Burner protection (F05) has two entities at Home Assistant that are still to be withdrawn once it is off. Kept
    /// also when the settings are reset, because nobody else would know of them.
    [[nodiscard]] bool burner_was_announced();
    /// Writes only if it was different.
    void note_burner_announced(bool was_announced);
    /// The place for everything that the original does not know (docs/features/F11, B.2). If it cannot be opened,
    /// there is nothing to read, and writing fails; the settings of the original do not depend on it.
    [[nodiscard]] Storage& ours() { return ours_; }
    /// Where the settings stand, for the plan, which stores the target of the room itself.
    [[nodiscard]] StoragePair places() { return {storage_, ours_}; }
    [[nodiscard]] bool ours_are_stored() const { return ours_work_; }
    /// All settings get their defaults, the PID its start values. The rest of ours goes in save_now(), so that nothing
    /// comes back before the restart, which has to follow.
    void reset();
    /// Erases all of the partition `nvs`: settings, Wi-Fi, Bluetooth. Works also if it cannot be opened. Ours goes as
    /// in reset().
    void erase_everything();

    [[nodiscard]] settings::Settings& values() { return values_; }
    [[nodiscard]] const settings::Settings& values() const { return values_; }

private:
    [[nodiscard]] network::Storage open();
    void start_ours();

    settings::Settings& values_;
    NvsStorage storage_;
    NvsStorage ours_;
    bool flash_works_ = false;
    bool ours_work_ = false;
    bool was_reset_ = false;
    network::Storage state_ = network::Storage::Closed;
    settings::Saver saver_;
    std::optional<settings::Watch> watch_;  // starts with the loaded values
};

}  // namespace ot3::app
