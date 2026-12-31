#include "ot3/settings_storage.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <string_view>
#include <variant>

#include "ot3/elapsed.h"
#include "ot3/room_limits.h"
#include "ot3/settings_checks.h"
#include "ot3/settings_migration.h"
#include "ot3/time_zone.h"

namespace ot3::settings {

namespace {

constexpr std::uint32_t kSaveDelayMs = 5000;  // spec 03a, 4.2

/// NVS may erase a page of the flash also for an entry that it then refuses. Once an hour for ten years stays below the
/// 100,000 times that a page endures.
constexpr std::uint32_t kNextTryMs = 3'600'000;

// The functions for the single types are not inlined, so that their stack frames do not add up in one.

/// The storage of the original ends a text at the first zero.
[[gnu::noinline]] bool write_text(std::string_view key, std::string_view text, Storage& storage) {
    return storage.write(key, StoredType::Text, std::as_bytes(std::span(text.substr(0, text.find('\0')))));
}

Storage& place_of(Id id, const StoragePair& storage) {
    return is_ours(id) ? storage.ours() : storage.original();
}

[[gnu::noinline]] bool write_setting(Id id, const Value& value, const StoragePair& places) {
    const std::string_view key = row_of(id).key;
    Storage& storage = place_of(id, places);
    if (const float* number = std::get_if<float>(&value)) {
        return write_number(storage, key, *number);
    }
    if (const std::int32_t* whole = std::get_if<std::int32_t>(&value)) {
        return write_number(storage, key, *whole);
    }
    if (const std::uint8_t* byte = std::get_if<std::uint8_t>(&value)) {
        return write_number(storage, key, *byte);
    }
    if (const bool* flag = std::get_if<bool>(&value)) {
        return write_number(storage, key, static_cast<std::uint8_t>(*flag ? 1 : 0));
    }
    return write_text(key, *std::get_if<std::string_view>(&value), storage);
}

/// "Use as PID floor" on the page makes CH min the floor and sets CH min to 0. As long as the floor is not stored, this
/// 0 is not stored either, otherwise both would be 0 after the next start.
bool waits_for_floor(Id id, const Settings& settings) {
    return id == Id::ChMin && settings.get<Id::ChMin>() == 0.0F && settings.get<Id::PidFloor>() != 0.0F &&
           settings.not_stored()[index_of(Id::PidFloor)];
}

/// True if there is an entry for it, of whatever type.
[[gnu::noinline]] bool has_entry(Id id, Settings& settings, const StoragePair& storage) {
    const std::span<std::byte> buffer = std::as_writable_bytes(settings.text_buffer());
    Storage& place = place_of(id, storage);
    constexpr std::array kTypes = {
        StoredType::U8, StoredType::I32, StoredType::U32, StoredType::I64, StoredType::Blob, StoredType::Text,
    };
    return std::ranges::any_of(kTypes,
                               [&](StoredType type) { return place.read(row_of(id).key, type, buffer).has_value(); });
}

/// The storage never holds "on" without a password that can be used: with that the original refuses everybody on its
/// page. So "on" waits for the password, and one that is taken away stays until "off" is stored.
[[gnu::noinline]] bool waits_for_login(Id id, const Settings& settings) {
    if (id != Id::WebAuthEn && id != Id::WebAuthHash) {
        return false;
    }
    const Id other = id == Id::WebAuthEn ? Id::WebAuthHash : Id::WebAuthEn;
    // Unsaved too: the next try of what was refused may come before a new change is due.
    const bool other_waits = settings.not_stored()[index_of(other)] || settings.unsaved()[index_of(other)];
    const bool is_on = settings.get<Id::WebAuthEn>();
    const bool has_password = is_password_hash(settings.get<Id::WebAuthHash>());
    return id == Id::WebAuthEn ? is_on && (!has_password || other_waits) : !has_password && (is_on || other_waits);
}

/// True if a missing entry means the value in use. Not for ours: their place is not full, and a missing PID floor
/// means that nobody was asked. Not for the topics: without an entry the next start chooses them.
[[gnu::noinline]] bool is_default_of_original(Id id, const Settings& settings) {
    return !is_ours(id) && id != Id::MqttIdTopics && settings.value(id) == row_of(id).standard;
}

/// Writes settings one after the other. As soon as the storage has refused one, a default is stored by erasing the
/// entry: that needs no free place and makes some.
class Writer {
public:
    Writer(Settings& settings, const StoragePair& storage, const SettingsDeviations& fixes)
        : settings_(&settings), storage_(&storage), fixes_(&fixes) {}

    void write(Id id) {
        settings_->mark_saved(id);  // before the writing, so that a change meanwhile counts as unsaved again
        settings_->mark_stored(id, store(id));
    }

private:
    [[nodiscard, gnu::noinline]] bool store(Id id) {
        if (waits_for_floor(id, *settings_) || (fixes_->password_before_login && waits_for_login(id, *settings_))) {
            return false;
        }
        const bool can_be_erased = fixes_->refused_default_erased && is_default_of_original(id, *settings_);
        if (!(is_full_ && can_be_erased) && write_setting(id, settings_->value(id), *storage_)) {
            return true;
        }
        is_full_ = is_full_ || !is_ours(id);
        return can_be_erased && erase(id);
    }

    [[nodiscard, gnu::noinline]] bool erase(Id id) {
        storage_->original().erase(row_of(id).key);
        return !has_entry(id, *settings_, *storage_);
    }

    Settings* settings_;
    const StoragePair* storage_;
    const SettingsDeviations* fixes_;
    bool is_full_ = false;
};

/// The order matters if the power goes in between, and in a full storage. First what is ours, see waits_for_floor(),
/// and the mode "off": then nothing heats without a limit that a reset has already taken away. Last what needs others:
/// "on" for the login, and what cannot be erased and needs a place that others have left: the topics, and Kp and Ki,
/// which a reset does not set to their defaults.
[[gnu::noinline]] int turn_of(Id id, const Settings& settings, const SettingsDeviations& fixes) {
    const bool is_off = id == Id::ChMode && settings.get<Id::ChMode>() == "off";
    if (is_ours(id) || (is_off && fixes.refused_default_erased)) {
        return 0;
    }
    const bool is_login = id == Id::WebAuthEn && settings.get<Id::WebAuthEn>() && fixes.password_before_login;
    const bool needs_place = id == Id::MqttIdTopics || id == Id::PidKp || id == Id::PidKi;
    return is_login || (needs_place && fixes.refused_default_erased) ? 2 : 1;
}

[[gnu::noinline]] void write_settings(const std::bitset<kCount>& wanted, Settings& settings, const StoragePair& storage,
                                      const SettingsDeviations& fixes) {
    Writer writer(settings, storage, fixes);
    for (const int turn : {0, 1, 2}) {
        for (const Row& row : kTable) {
            if (wanted[index_of(row.id)] && turn_of(row.id, settings, fixes) == turn) {
                writer.write(row.id);
            }
        }
    }
}

/// What the storage has refused and gets once more.
std::bitset<kCount> to_try_again(const Settings& settings, const SettingsDeviations& fixes) {
    return fixes.failed_saves_told ? settings.not_stored() : std::bitset<kCount>();
}

/// An empty schedule has no points, and that is what the user gets; it is not taken from a request (B123).
bool is_loaded(Id id, const Value& stored, const SettingsDeviations& fixes) {
    if (id == Id::Schedule && stored == Value(std::string_view())) {
        return true;
    }
    SettingsDeviations checks = fixes;
    checks.backup_checked = true;
    checks.senseless_refused = true;
    return !(fixes.stored_values_checked || is_ours(id)) || is_usable(id, stored, checks);
}

// The functions that load return false if there is nothing that can be used.

template <typename Number>
[[gnu::noinline]] bool load_number(Id id, Settings& settings, Storage& storage, const SettingsDeviations& fixes) {
    const std::optional<Number> stored = read_number<Number>(storage, row_of(id).key);
    return stored.has_value() && is_loaded(id, *stored, fixes) && settings.load(id, *stored);
}

[[gnu::noinline]] bool load_float(Id id, Settings& settings, Storage& storage, const SettingsDeviations& fixes) {
    const std::optional<float> stored = read_number<float>(storage, row_of(id).key);
    return stored.has_value() && (std::isfinite(*stored) || !fixes.finite_numbers_only) &&
           is_loaded(id, *stored, fixes) && settings.load(id, kept_form(id, *stored));
}

/// In the original any number but 1 is off.
[[gnu::noinline]] bool load_flag(Id id, Settings& settings, Storage& storage, const SettingsDeviations& fixes) {
    const std::optional<std::uint8_t> stored = read_number<std::uint8_t>(storage, row_of(id).key);
    return stored.has_value() && (*stored <= 1 || !fixes.stored_values_checked) && settings.load(id, *stored == 1);
}

/// Any other text than "water" is off in the original too, and the default would switch the hot water on.
[[gnu::noinline]] void load_hot_water_off(Settings& settings) {
    constexpr std::string_view kOff = "off";
    std::ranges::copy(kOff, settings.text_buffer().begin());
    settings.load_text(Id::DhwMode, kOff.size());
}

[[gnu::noinline]] bool is_time_zone(std::string_view rule) {
    return TimeZone::parse(rule).has_value();
}

/// A rule for the time zone that cannot be read stays, but acts as UTC: that is worth a line in the log.
[[gnu::noinline]] bool load_text(Id id, Settings& settings, Storage& storage, const SettingsDeviations& fixes) {
    const std::span<char> buffer = settings.text_buffer();
    const std::optional<std::size_t> length =
        storage.read(row_of(id).key, StoredType::Text, std::as_writable_bytes(buffer));
    if (!length.has_value()) {
        return false;
    }
    const std::string_view text(buffer.data(), *length);
    if (!is_loaded(id, text, fixes)) {
        if (id == Id::DhwMode) {
            load_hot_water_off(settings);
        }
        return false;
    }
    const bool acts = id != Id::Tz || !fixes.stored_values_checked || is_time_zone(text);
    settings.load_text(id, *length);
    return acts;
}

bool load_setting(Id id, Settings& settings, Storage& storage, const SettingsDeviations& fixes) {
    switch (type_of(id)) {
        case Type::Flag:
            return load_flag(id, settings, storage, fixes);
        case Type::Byte:
            return load_number<std::uint8_t>(id, settings, storage, fixes);
        case Type::Whole:
            return load_number<std::int32_t>(id, settings, storage, fixes);
        case Type::Number:
            return load_float(id, settings, storage, fixes);
        case Type::Text:
            break;
    }
    return load_text(id, settings, storage, fixes);
}

/// Not put_right(): a start alone writes nothing into the original's storage. True if the stored one is not used.
[[gnu::noinline]] bool limit_setpoint_in_use(Settings& settings, const SettingsDeviations& fixes) {
    const float stored_c = settings.get<Id::RoomSp>();
    const float usable_c = fixes.stored_values_checked ? usable_target(settings, stored_c) : stored_c;
    const float kept_c = fixes.setpoint_follows_limits ? kept_within_room_limits(settings, usable_c) : usable_c;
    const bool is_other = kept_c < stored_c || kept_c > stored_c;  // false if it is no number, as in the original
    if (!is_other) {
        return false;
    }
    static_cast<void>(settings.load(Id::RoomSp, kept_c));
    settings.mark_unset(Id::RoomSp);
    return true;
}

}  // namespace

std::bitset<kCount> load_settings(Settings& settings, const StoragePair& storage, const SettingsDeviations& fixes) {
    std::bitset<kCount> unusable;
    move_floor_mode(storage.original());
    for (const Row& row : kTable) {
        if (load_setting(row.id, settings, place_of(row.id, storage), fixes)) {
            continue;
        }
        const bool is_bad = fixes.stored_values_checked && has_entry(row.id, settings, storage);
        unusable[index_of(row.id)] = is_bad;
        // The page asks a user of the PID floor patch once, so the answer 0 has to be stored too (F11, A.5).
        if (is_bad || row.id == Id::PidFloor) {
            settings.mark_unset(row.id);
        }
    }
    if (!has_entry(Id::MqttIdTopics, settings, storage)) {
        choose_topics(settings, storage.original());
    }
    if (limit_setpoint_in_use(settings, fixes) && has_entry(Id::RoomSp, settings, storage)) {
        unusable.set(index_of(Id::RoomSp));
    }
    return unusable;
}

bool has_never_heated(const StoragePair& storage) {
    // The schedule: only a long one fills the storage, and in a full one the mode "off" is stored by erasing its entry.
    constexpr std::array kSigns = {
        Id::ChMode, Id::HeatingAlgo, Id::PidKp, Id::PidKi, Id::ChMin, Id::ChLimit, Id::PidFloor, Id::Schedule,
    };
    return std::ranges::all_of(
        kSigns, [&](Id id) { return place_of(id, storage).look_for(row_of(id).key) == Presence::Missing; });
}

bool save_at_once(Id id, Settings& settings, const StoragePair& storage) {
    const bool is_stored = write_setting(id, settings.value(id), storage);
    settings.mark_stored(id, is_stored);
    if (is_stored) {
        settings.mark_saved(id);
    }
    return is_stored;
}

bool save_if_changed(Id id, Settings& settings, const StoragePair& storage) {
    const bool is_stored = !settings.unsaved()[index_of(id)] && !settings.not_stored()[index_of(id)];
    return is_stored || save_at_once(id, settings, storage);
}

std::bitset<kCount> Saver::pass(Settings& settings, const StoragePair& storage, std::uint32_t now_ms,
                                const SettingsDeviations& fixes) {
    if (settings.unsaved().none()) {
        first_change_ms_.reset();
    } else if (!first_change_ms_.has_value()) {
        first_change_ms_ = now_ms;
    }
    std::bitset<kCount> wanted;
    if (first_change_ms_.has_value() && has_elapsed(now_ms, *first_change_ms_, kSaveDelayMs)) {
        wanted = settings.unsaved();
    }
    if (has_elapsed(now_ms, last_try_ms_, kNextTryMs)) {
        wanted |= to_try_again(settings, fixes);
    }
    if (wanted.none()) {
        return {};
    }
    const std::bitset<kCount> failed = save(wanted, settings, storage, fixes);
    if (failed.any()) {
        last_try_ms_ = now_ms;
    }
    return failed;
}

std::bitset<kCount> Saver::before_restart(Settings& settings, const StoragePair& storage,
                                          const SettingsDeviations& fixes) {
    return fixes.saved_before_restart
               ? save(settings.unsaved() | to_try_again(settings, fixes), settings, storage, fixes)
               : std::bitset<kCount>();
}

std::bitset<kCount> Saver::save(std::bitset<kCount> wanted, Settings& settings, const StoragePair& storage,
                                const SettingsDeviations& fixes) {
    if (fixes.password_before_login && wanted[index_of(Id::WebAuthHash)]) {
        wanted[index_of(Id::WebAuthEn)] =
            wanted[index_of(Id::WebAuthEn)] || settings.not_stored()[index_of(Id::WebAuthEn)];
    }
    write_settings(wanted, settings, storage, fixes);
    first_change_ms_.reset();
    return settings.not_stored() & wanted;
}

}  // namespace ot3::settings
