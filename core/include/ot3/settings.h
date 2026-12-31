#pragma once

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <variant>

#include "ot3/settings_table.h"
#include "ot3/text_pool.h"

namespace ot3::settings {

/// The values of all settings, and which of them changed (spec 03a, 3). Starts with the defaults.
/// A text that is returned as a view is valid until any text setting changes. Texts share TextPool::kCapacity bytes.
class Settings {
public:
    Settings();
    Settings(const Settings&) = delete;
    Settings& operator=(const Settings&) = delete;
    Settings(Settings&&) = delete;
    Settings& operator=(Settings&&) = delete;
    ~Settings() = default;

    template <Id kId>
    [[nodiscard]] ValueOf<kId> get() const {
        const Value current = value(kId);
        return *std::get_if<ValueOf<kId>>(&current);
    }
    template <Id kId>
        requires(type_of(kId) != Type::Text)
    void set(ValueOf<kId> new_value) {
        static_cast<void>(set(kId, Value{new_value}));  // cannot fail: the type is right and numbers need no room
    }

    [[nodiscard]] Value value(Id id) const;
    /// Changes a setting. Floats closer than 0.000001 count as equal and change nothing, as in the original. There is
    /// no check of the range. False if the type is wrong or there is no room for the text; then nothing changes.
    [[nodiscard]] bool set(Id id, const Value& new_value);

    /// Free memory to build a new text in, for take_text. Any change of a text setting overwrites it.
    [[nodiscard]] std::span<char> text_buffer() { return texts_.spare(); }
    /// Changes a text setting to the first `length` characters of text_buffer().
    void take_text(Id id, std::size_t length);

    /// Puts in a stored value exactly as it is, and not as a change. False as for set().
    [[nodiscard]] bool load(Id id, const Value& stored);
    /// The same for a text that stands in text_buffer().
    void load_text(Id id, std::size_t length);

    /// Another value is in use than the stored one, which cannot be used as it is: the default, or for RoomSp the
    /// nearest one within its limits. The next set() then counts as a change, even if it sets the value in use:
    /// otherwise that choice would never reach the storage, and the next start could find the old value usable.
    void mark_unset(Id id) { unset_[index_of(id)] = true; }
    /// True for a setting that was marked so and has not been set since.
    [[nodiscard]] bool is_unset(Id id) const { return unset_[index_of(id)]; }

    /// Goes up with every change of any setting. A reader keeps the last number it has seen.
    [[nodiscard]] std::uint32_t revision() const { return revision_; }
    /// True if the setting was changed after the settings had this revision.
    [[nodiscard]] bool changed_since(Id id, std::uint32_t seen_revision) const {
        return std::span(changed_at_)[index_of(id)] > seen_revision;
    }

    /// Counts as a change for all readers, although the value stays: there is nothing to store.
    void announce(Id id);

    /// The settings that were changed and are not yet in the flash storage.
    [[nodiscard]] const std::bitset<kCount>& unsaved() const { return unsaved_; }
    void mark_saved(Id id) { unsaved_[index_of(id)] = false; }

    /// The settings whose value in use the storage has refused: lost at the next start, unless it takes them later.
    [[nodiscard]] const std::bitset<kCount>& not_stored() const { return not_stored_; }
    /// Whoever tries to store a setting says here how that ended.
    void mark_stored(Id id, bool is_stored) { not_stored_[index_of(id)] = !is_stored; }

private:
    /// Copies a text into text_buffer(). False if it is too long.
    [[nodiscard]] bool buffer_text(std::string_view text);
    void mark_changed(Id id);

    std::array<std::uint32_t, kCount> bits_{};  ///< the values of all types but text
    TextPool texts_;
    std::array<std::uint32_t, kCount> changed_at_{};  ///< the revision each setting got its value in; 0 = never changed
    std::uint32_t revision_ = 0;
    std::bitset<kCount> unsaved_;
    std::bitset<kCount> not_stored_;
    std::bitset<kCount> unset_;
};

/// After a reset or a restored backup has set it: a learned value counts as changed also if the setting had it
/// already, because what was learned since the last hourly save is not in the setting yet (B185).
void announce_learned_value(Settings& settings, Id id);

/// Every setting gets its default, learned values and the password of the web page too (spec 03a, 4.9).
void reset_to_defaults(Settings& settings);

/// The PID of a thermostat that nobody has heated with yet, and after a reset. These are no defaults: a missing entry
/// goes on meaning the original's 30, 0.01 and no floor, so that an update changes nobody's heating
/// (docs/design-decisions.md, 89).
inline constexpr float kStartKp = 20.0F;
inline constexpr float kStartKi = 0.005F;
inline constexpr float kStartFloorC = 25.0F;
void set_start_values(Settings& settings);

/// A reset that the user asks for: the defaults, and the start values of the PID. `ours_are_stored`: without a place
/// for the floor all three stay at their defaults, because Kp and Ki alone were not meant.
void reset_as_new(Settings& settings, bool ours_are_stored);

/// Our settings that somebody has chosen: they differ from their default, and the PID floor also from its start value.
/// They act again after a visit to the original (docs/features/F11, B.2).
[[nodiscard]] std::bitset<kCount> ours_in_use(const Settings& settings);
/// Sets those to their defaults and nothing else.
void reset_ours(Settings& settings);

}  // namespace ot3::settings
