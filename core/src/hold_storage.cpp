#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <utility>

#include "ot3/calendar.h"
#include "ot3/elapsed.h"
#include "ot3/hold.h"
#include "ot3/our_entries.h"
#include "ot3/room_limits.h"
#include "ot3/settings_storage.h"

/// How a hold and its target are stored. Off, as in the original: the hold at once, the target 5 s later with the
/// settings. With ScheduleDeviations::target_stored_at_once in steps, so that after a power cut between any two of
/// them, or if the storage refuses one, the next start finds a hold with its own target, or none and the target from
/// before it. A stored hold with another target than its own does no harm: it ends in the first pass and the target
/// stays (spec 03b, 4.5). What was refused is tried again, hold and target together.
namespace ot3::schedule {

namespace {

using settings::Id;

/// The entry for the time that is left, without gaps.
struct TimeLeft {
    std::int64_t until_s = 0;
    std::int64_t started_s = 0;
    std::uint32_t pending_s = 0;
    std::uint32_t left_s = 0;
};
using TimeLeftBytes = std::array<std::byte, sizeof(TimeLeft)>;
static_assert(sizeof(TimeLeft) == 2 * (sizeof(std::int64_t) + sizeof(std::uint32_t)));

template <typename Number>
[[gnu::noinline]] Number read_or(Storage& storage, std::string_view key, Number missing) {
    return read_number<Number>(storage, key).value_or(missing);
}

template <typename Number>
[[gnu::noinline]] bool write(Storage& storage, std::string_view key, Number value) {
    return write_number(storage, key, value);
}

/// A stored temperature, or `otherwise`.
[[gnu::noinline]] float read_temperature(Storage& storage, std::string_view key, float otherwise,
                                         const ScheduleDeviations& fixes) {
    const float stored_c = read_or(storage, key, otherwise);
    return std::isfinite(stored_c) || !fixes.finite_numbers_only ? stored_c : otherwise;
}

/// True if there is such an entry, but another value is in use.
[[gnu::noinline]] bool is_replaced(Storage& storage, std::string_view key, float in_use_c) {
    return read_or(storage, key, in_use_c) != in_use_c;
}

}  // namespace

void Hold::load(const settings::Settings& settings, const PlanStorage& storage) {
    const auto stored_mode = read_or(storage.original(), "mode", std::uint8_t{0});
    if (stored_mode > static_cast<std::uint8_t>(HoldMode::Vacation)) {
        return;
    }
    mode_ = static_cast<HoldMode>(stored_mode);
    temperature_c_ = read_temperature(storage.original(), "temp", settings.get<Id::RoomSp>(), fixes_);
    previous_c_ = read_temperature(storage.original(), "revert", temperature_c_, fixes_);
    until_s_ = read_or(storage.original(), "until", std::int64_t{0});
    started_s_ = read_or(storage.original(), "start", std::int64_t{0});
    pending_s_ = read_or(storage.original(), "pend", std::uint32_t{0});
    if (fixes_.setpoint_within_limits) {
        previous_c_ = settings::usable_target(settings, previous_c_);
        limit_in_use(settings);
    }
    is_previous_unusable_ = mode_ != HoldMode::Off && is_replaced(storage.original(), "revert", previous_c_);
    if (fixes_.hold_ends_without_clock) {
        load_time_left(storage.ours());
    }
}

/// If the start has not taken the stored setpoint as it is, the limits count for the hold too, so it goes on; also in
/// the rare case that the two did not belong together before (spec 03b, 4.5). In the storage it stays as it is (F11).
[[gnu::noinline]] void Hold::limit_in_use(const settings::Settings& settings) {
    const float within_c = settings::kept_within_room_limits(settings, temperature_c_);
    if (settings.is_unset(Id::RoomSp) && within_c != temperature_c_) {
        stored_temperature_c_ = std::exchange(temperature_c_, within_c);
    }
}

/// Our entry, if it is about this hold. A hold that was started by the original has none, but there may be an old one
/// from before a visit to the original.
[[gnu::noinline]] std::optional<std::uint32_t> Hold::stored_time_left(Storage& ours) const {
    TimeLeftBytes bytes{};
    if (ours.read(our_entries::kHoldLeft, StoredType::Blob, bytes) != bytes.size()) {
        return std::nullopt;
    }
    const auto stored = std::bit_cast<TimeLeft>(bytes);
    const bool is_of_this_hold =
        stored.until_s == until_s_ && stored.started_s == started_s_ && stored.pending_s == pending_s_;
    return is_of_this_hold ? std::optional(stored.left_s) : std::nullopt;
}

/// Without an entry the whole duration counts, if that is known.
[[gnu::noinline]] void Hold::load_time_left(Storage& ours) {
    const bool duration_known = until_s_ > started_s_ && started_s_ > 0;
    const std::int64_t most_s = duration_known ? until_s_ - started_s_ : pending_s_;
    const std::uint32_t loaded_s = stored_time_left(ours).value_or(static_cast<std::uint32_t>(
        std::clamp(most_s, std::int64_t{0}, std::int64_t{kMostHoldMinutes} * kSecondsPerMinute)));
    if (loaded_s > 0) {
        left_s_ = loaded_s;
        pending_s_ = std::min(pending_s_, loaded_s);
    }
}

[[gnu::noinline]] void Hold::save_time_left(Storage& ours) const {
    if (!fixes_.hold_ends_without_clock) {
        return;
    }
    if (left_s_.has_value()) {
        const TimeLeft entry{.until_s = until_s_, .started_s = started_s_, .pending_s = pending_s_, .left_s = *left_s_};
        // If it fails, the hold goes on without it, like the others.
        static_cast<void>(ours.write(our_entries::kHoldLeft, StoredType::Blob, std::bit_cast<TimeLeftBytes>(entry)));
    } else {
        ours.erase(our_entries::kHoldLeft);
    }
}

/// All entries but the mode. If the time that is left is refused, the whole duration counts after a restart.
[[gnu::noinline]] bool Hold::save_values(const PlanStorage& storage) const {
    Storage& holds = storage.original();
    bool all_written = write(holds, "temp", stored_temperature_c_.value_or(temperature_c_));
    all_written = write(holds, "revert", previous_c_) && all_written;
    all_written = write(holds, "until", until_s_) && all_written;
    all_written = write(holds, "start", started_s_) && all_written;
    all_written = write(holds, "pend", pending_s_) && all_written;
    save_time_left(storage.ours());
    return all_written;
}

/// In the order of the original.
bool Hold::save(const PlanStorage& storage) const {
    const bool mode_written = write(storage.original(), "mode", static_cast<std::uint8_t>(mode_));
    return save_values(storage) && mode_written;
}

/// The hold goes on with the same target. One that could not be stored stays out of the storage.
void Hold::save_changes(const PlanStorage& storage) const {
    if (is_stored_) {
        static_cast<void>(save(storage));
    }
}

/// The target in use. After a refusal nobody knows which one the storage has.
bool Hold::store_target(settings::Settings& settings, const PlanStorage& storage) const {
    return is_stored_ ? settings::save_if_changed(Id::RoomSp, settings, storage.settings())
                      : settings::save_at_once(Id::RoomSp, settings, storage.settings());
}

/// Before a hold begins or gets another target: there is none, and the target is that of before it. Changes the
/// setting too. False if the storage refuses a step; then the new hold must not be stored.
[[gnu::noinline]] bool Hold::store_none(settings::Settings& settings, const PlanStorage& storage,
                                        std::int64_t unix_s) const {
    if (!fixes_.target_stored_at_once) {
        return true;
    }
    if (mode_ != HoldMode::Off) {
        set_target_back(settings, unix_s);
    }
    const bool none_is_stored = mode_ == HoldMode::Off && is_stored_;
    return store_target(settings, storage) &&
           (none_is_stored || write(storage.original(), "mode", static_cast<std::uint8_t>(HoldMode::Off)));
}

/// After store_none(). The mode comes last, because with it the hold counts.
[[gnu::noinline]] void Hold::store_new(bool may_store, settings::Settings& settings, const PlanStorage& storage) {
    if (!fixes_.target_stored_at_once) {
        static_cast<void>(save(storage));
        return;
    }
    is_stored_ =
        may_store && save_values(storage) && write(storage.original(), "mode", static_cast<std::uint8_t>(mode_));
    if (is_stored_) {
        // If this fails, the Saver tries it again.
        static_cast<void>(settings::save_if_changed(Id::RoomSp, settings, storage.settings()));
    } else {
        // Without its hold the target must not outlive a restart: not for the Saver, store_again() does it.
        settings.mark_saved(Id::RoomSp);
        settings.mark_stored(Id::RoomSp, true);
    }
}

/// First the target from after the hold: without it the hold stays in the storage.
void Hold::store_end(settings::Settings& settings, const PlanStorage& storage) {
    if (!fixes_.target_stored_at_once) {
        static_cast<void>(save(storage));
        return;
    }
    is_stored_ = store_target(settings, storage) && save(storage);
}

/// An end that was refused would let the hold come back with a target that happens to be its own; a hold that was
/// refused would be lost at the next restart, and with it the target that was set before it.
void Hold::store_again(settings::Settings& settings, const PlanStorage& storage, std::uint32_t now_ms,
                       std::int64_t unix_s) {
    constexpr std::uint32_t kNextTryMs = 900'000;
    if (is_stored_) {
        refused_ms_.reset();
        return;
    }
    const std::uint32_t last_try_ms = refused_ms_.value_or(now_ms);
    const bool is_due = has_elapsed(now_ms, last_try_ms, kNextTryMs);
    refused_ms_ = is_due ? now_ms : last_try_ms;
    if (!is_due) {
        return;
    }
    if (mode_ == HoldMode::Off) {
        store_end(settings, storage);
        return;
    }
    const bool may_store = store_none(settings, storage, unix_s);
    settings.set<Id::RoomSp>(temperature_c_);
    store_new(may_store, settings, storage);
}

}  // namespace ot3::schedule
