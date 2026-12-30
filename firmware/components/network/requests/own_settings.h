#pragma once

#include <array>
#include <bitset>

#include "json_printer.h"
#include "ot3/network/readings.h"
#include "ot3/not_taken.h"
#include "ot3/settings.h"

/// The settings that only this firmware has (docs/features/F11, B.2). While their place cannot be used, the page says
/// so for them alone, and saving one of them fails.
namespace ot3::network {

/// `pidFloor`: `null` as long as nobody has chosen one, so that the page can ask a user of the patch once (F11, A.5).
void write_pid_floor(JsonPrinter& json, const settings::Settings& settings, const Readings& readings);

/// `extraSettings` if they cannot be stored, or `backInUse` with those that act again. Nothing in between.
void write_own_settings(JsonPrinter& json, const settings::Settings& settings, const Readings& readings);

/// Remembers the values, so that a request cannot change what would be lost at the next start.
class OwnSettingsBefore {
public:
    explicit OwnSettingsBefore(const settings::Settings& settings);

    /// Puts back what has changed since, and tells which ones. With the PID floor also CH min: the page moves the value
    /// of a user of the patch from there to the floor, and would otherwise leave both at 0 (F11, A.5).
    [[nodiscard]] std::bitset<settings::kCount> put_back(settings::Settings& settings) const;

private:
    static constexpr std::size_t kFirst = settings::index_of(settings::Id::OpenWindowEn);

    std::array<settings::Value, settings::kCount - kFirst> values_;
    std::bitset<settings::kCount> unset_;
    std::bitset<settings::kCount> unsaved_;
    float ch_min_c_;
};

/// Notes the settings that put_back() has named, each as in `/save-config`.
void note_lost(const std::bitset<settings::kCount>& lost, settings::NotTaken& not_taken);

}  // namespace ot3::network
