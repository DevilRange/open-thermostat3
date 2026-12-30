#pragma once

#include <cstdint>
#include <optional>

#include "ot3/update/early_crashes.h"
#include "ot3/update/slots.h"
#include "ot3/update/trial.h"
#include "ot3/update/update_record.h"

namespace ot3::update {

/// What the caller has to do next.
enum class Next : std::uint8_t {
    GoOn,
    Restart,  ///< at once; the version before this one starts then
};

/// Sees to it that a version that works is running: trial of a new one, return to the one before (F08, section 5).
/// Every step is made in such an order that the power may go at any moment.
class VersionGuard {
public:
    /// Such a bootloader does not know trial starts, so the starts are counted here.
    static constexpr std::uint8_t kMostStarts = 3;

    VersionGuard(Slots& slots, RecordStore& store) : slots_(slots), store_(store) {}
    ~VersionGuard() = default;
    VersionGuard(const VersionGuard&) = delete;
    VersionGuard& operator=(const VersionGuard&) = delete;
    VersionGuard(VersionGuard&&) = delete;
    VersionGuard& operator=(VersionGuard&&) = delete;

    /// At every start, before anything that could crash. early_crashes: from EarlyCrashes.
    [[nodiscard]] Next start(const FileFacts& running, std::uint32_t early_crashes, std::uint32_t now_ms);
    /// Once a second.
    [[nodiscard]] Next tick(std::uint32_t now_ms, const Health& health);
    /// Before every restart that the owner wants: a version on trial is confirmed if all checks are true now, else
    /// removed. The page has said so before.
    void prepare_restart(std::uint32_t now_ms, const Health& health);
    /// The owner goes back during the trial.
    [[nodiscard]] Next end_trial();

    /// Before the program in the other slot is chosen: from now on it counts as tried. False if that cannot be stored.
    [[nodiscard]] bool announce(const FileFacts& next, const Answered& before);
    /// It was not chosen after all.
    void withdraw();
    /// The notice on the page was closed.
    void close_notice();
    /// Partners that were lost with this version answer again, so the notice no longer speaks of them.
    void note_answering(const Partners& answering);

    /// This version came from outside, so the vendor's may have run before it (F11, B2). True until it is answered.
    [[nodiscard]] bool was_away() { return store_.visit() == Visit::Back; }
    void note_away_answered() { store_.note_visit(Visit::None); }
    /// The same, but only until the next start: for what has to be forgotten once (design decision 66).
    [[nodiscard]] bool is_first_start_back() const { return is_first_start_back_; }

    /// The version in the other slot did not pass, or was left itself. It is not offered and not started again.
    [[nodiscard]] bool has_other_failed();

    [[nodiscard]] bool is_on_trial() const { return trial_.has_value(); }
    [[nodiscard]] std::uint32_t seconds_left(std::uint32_t now_ms) const;
    /// False on a thermostat whose bootloader does not know trial starts.
    [[nodiscard]] bool returns_by_itself() const { return bootloader_ != Bootloader::Old; }
    /// The last change of version, or nullptr.
    [[nodiscard]] const UpdateRecord* last() const { return has_record_ ? &record_ : nullptr; }

private:
    [[nodiscard]] bool is_about_running() const { return has_record_ && record_.build == running_.build; }
    [[nodiscard]] bool is_back();
    [[nodiscard]] bool has_ended_here() const;
    [[nodiscard]] bool has_missed_trial(SlotState running_state) const;
    [[nodiscard]] bool was_tried_in_vain();
    void settle_own_record(SlotState running_state);
    void settle_record(SlotState running_state);
    [[nodiscard]] bool is_about_removed_copy(SlotState running_state);
    void note_return_from_outside();
    [[nodiscard]] Next begin_trial(std::uint32_t now_ms, std::uint32_t early_crashes);
    [[nodiscard]] Next leave_crashing();
    [[nodiscard]] Next leave(ReturnReason reason);
    [[nodiscard]] Next stay(ReturnReason reason);
    void write_own_record(ReturnReason reason);
    void confirm(const Partners& answering);
    void write_new_record(const FileFacts& from, const FileFacts& to, const Answered& before);
    void store(Outcome outcome, ReturnReason reason);

    Slots& slots_;
    RecordStore& store_;
    FileFacts running_;
    FileFacts other_;
    UpdateRecord record_;
    bool has_record_ = false;
    Bootloader bootloader_ = Bootloader::Unknown;
    std::optional<Trial> trial_;
    bool is_first_start_back_ = false;
};

}  // namespace ot3::update
