#include "ot3/update/version_guard.h"

namespace ot3::update {

/// This version is the one that was returned to.
bool VersionGuard::is_back() {
    if (!has_record_ || record_.outcome != Outcome::Returned) {
        return false;
    }
    if (is_about_running()) {
        // The same file was installed twice. Without a bootloader that knows trials the two slots would take turns.
        return slots_.read_other(other_) && other_.build == record_.build;
    }
    return record_.from.view() == running_.version.view();
}

/// The trial of this version is over, only the confirmation was cut off by the power.
bool VersionGuard::has_ended_here() const {
    return is_about_running() && (record_.outcome == Outcome::Confirmed || record_.outcome == Outcome::Kept);
}

/// Chosen, but its entry in the list of starts was lost before its trial, so the bootloader does not watch it.
bool VersionGuard::has_missed_trial(SlotState running_state) const {
    return running_state == SlotState::None && is_about_running() && record_.outcome == Outcome::Pending &&
           record_.starts == 0;
}

/// The version of the record does not run. Was it tried, or did the power go before it could start?
bool VersionGuard::was_tried_in_vain() {
    const SlotState other_state = slots_.other_state();
    if (record_.outcome == Outcome::Pending) {
        return record_.starts > 0 || other_state == SlotState::Removed;
    }
    // Noted as confirmed, but the power went before the bootloader's list knew it.
    return record_.outcome == Outcome::Confirmed && other_state != SlotState::Confirmed && slots_.read_other(other_) &&
           other_.build == record_.build;
}

/// A bootloader that does not know trial starts leaves no mark in its list, so the record counts too.
bool VersionGuard::has_other_failed() {
    return slots_.other_state() == SlotState::Removed || (has_record_ && record_.outcome == Outcome::Returned &&
                                                          slots_.read_other(other_) && other_.build == record_.build);
}

/// The version of the record runs, but not on trial. Is there still something to be settled about it?
void VersionGuard::settle_own_record(SlotState running_state) {
    if (record_.outcome != Outcome::Pending && record_.outcome != Outcome::Returned) {
        return;
    }
    if (running_state == SlotState::Removed || running_state == SlotState::None) {
        // Its trial was cut off, and yet the bootloader has started it: there is nothing else that starts.
        store(Outcome::Kept, record_.reason == ReturnReason::None ? ReturnReason::Crash : record_.reason);
    } else if (record_.outcome == Outcome::Pending) {
        store(Outcome::Confirmed, ReturnReason::None);
    } else {
        withdraw();  // the power went before the return
    }
}

/// The same file was installed twice, and the copy in the other slot is the one that was tried and left. A bootloader
/// that does not know trials leaves no mark on it, then the record says so.
bool VersionGuard::is_about_removed_copy(SlotState running_state) {
    return running_state == SlotState::Confirmed && slots_.read_other(other_) && other_.build == record_.build &&
           (record_.outcome == Outcome::Returned || slots_.other_state() == SlotState::Removed);
}

/// Brings the record into line with what has really started.
void VersionGuard::settle_record(SlotState running_state) {
    if (!has_record_) {
        return;
    }
    if (is_about_running() && !is_about_removed_copy(running_state)) {
        settle_own_record(running_state);
    } else if (was_tried_in_vain()) {
        store(Outcome::Returned, record_.reason == ReturnReason::None ? ReturnReason::Crash : record_.reason);
    } else if (record_.outcome == Outcome::Pending) {
        withdraw();
    }
}

Next VersionGuard::start(const FileFacts& running, std::uint32_t early_crashes, std::uint32_t now_ms) {
    running_ = running;
    has_record_ = store_.load(record_);
    const SlotState state = slots_.running_state();
    if (store_.visit() == Visit::Leaving) {
        if (state == SlotState::Confirmed) {
            // Nobody has installed this version again, so the vendor's did not start or did not stay.
            store_.note_visit(Visit::None);
        } else {
            note_return_from_outside();
        }
    }
    const bool is_trial_start = state == SlotState::New || state == SlotState::OnTrial;
    bootloader_ = store_.bootloader();
    if (is_trial_start) {
        bootloader_ = state == SlotState::New ? Bootloader::Old : Bootloader::KnowsTrials;
    }
    if (has_missed_trial(state)) {
        return begin_trial(now_ms, early_crashes);
    }
    if (!is_trial_start) {
        settle_record(state);
        // Only once: if there is nothing to return to, trying again at every crash would not help. And never back to a
        // version that was left itself.
        return early_crashes == EarlyCrashes::kTooMany && !has_other_failed() ? leave_crashing() : Next::GoOn;
    }
    store_.note_bootloader(bootloader_);
    if (is_back() || has_ended_here()) {
        (void)slots_.confirm_running();
        return Next::GoOn;
    }
    return begin_trial(now_ms, early_crashes);
}

void VersionGuard::note_return_from_outside() {
    store_.note_visit(Visit::Back);
    is_first_start_back_ = true;  // also if the user has not answered yet about an earlier time
}

Next VersionGuard::begin_trial(std::uint32_t now_ms, std::uint32_t early_crashes) {
    if (!is_about_running() || record_.outcome != Outcome::Pending) {
        // Installed by USB or by the vendor's version. Whether the STM32 answered before is not known; without it
        // nothing heats.
        note_return_from_outside();
        (void)slots_.read_other(other_);
        write_new_record(other_, running_, {});
    }
    // The crashes are counted in another memory, so they count even if the storage does not work.
    const bool has_failed = record_.starts >= kMostStarts || early_crashes >= EarlyCrashes::kTooMany;
    if (bootloader_ == Bootloader::Old && has_failed) {
        return leave(ReturnReason::Crash);
    }
    if (record_.starts < kMostStarts) {
        ++record_.starts;
    }
    (void)store_.save(record_);  // if the storage does not work, the trial will show it
    trial_.emplace(now_ms, record_.before.stm32);
    return Next::GoOn;
}

/// This version was good once, but does not get far any more.
Next VersionGuard::leave_crashing() {
    // Without an entry in the list, the program in the other slot may have been written and never started, because the
    // power went before it was chosen. So it gets a trial, and this version stays the one to return to.
    if (slots_.other_state() == SlotState::None && slots_.read_other(other_)) {
        if (bootloader_ != Bootloader::KnowsTrials && !other_.is_vendors) {
            // If it crashed at once, perhaps nothing would bring this version back. Only the owner may decide that.
            // The vendor's version is there from before the first installation.
            write_own_record(ReturnReason::Restarts);
            return stay(ReturnReason::Restarts);
        }
        (void)announce(other_, {});
        if (slots_.start_other()) {
            return Next::Restart;
        }
        withdraw();
    }
    return leave(ReturnReason::Restarts);
}

void VersionGuard::write_own_record(ReturnReason reason) {
    if (!is_about_running()) {
        (void)slots_.read_other(other_);
        write_new_record(other_, running_, {});
    }
    record_.is_seen = reason == ReturnReason::User;
}

/// Nothing to return to: a version with a fault is better than none, and than two that take turns. The page tells it.
Next VersionGuard::stay(ReturnReason reason) {
    store(Outcome::Kept, reason);
    (void)slots_.confirm_running();
    return Next::GoOn;
}

Next VersionGuard::leave(ReturnReason reason) {
    trial_.reset();
    write_own_record(reason);
    if (slots_.other_state() != SlotState::Removed) {
        store(Outcome::Returned, reason);  // first, because after the next call the other version may start
        if (slots_.leave_running()) {
            return Next::Restart;
        }
    }
    return stay(reason);
}

void VersionGuard::confirm(const Partners& answering) {
    trial_.reset();
    record_.lost = without(record_.before.partners, answering);
    record_.is_seen = !has_any(record_.lost);
    store(Outcome::Confirmed, ReturnReason::None);
    if (!slots_.confirm_running()) {
        (void)slots_.confirm_running();
    }
}

Next VersionGuard::tick(std::uint32_t now_ms, const Health& health) {
    if (!trial_.has_value()) {
        return Next::GoOn;
    }
    switch (trial_->judge(now_ms, health)) {
        case Verdict::Wait:
            break;
        case Verdict::Confirm:
            confirm(health.answering);
            break;
        case Verdict::Return:
            return leave(trial_->reason());
    }
    return Next::GoOn;
}

void VersionGuard::prepare_restart(std::uint32_t now_ms, const Health& health) {
    if (!trial_.has_value()) {
        return;
    }
    if (trial_->judge(now_ms, health) == Verdict::Confirm) {
        confirm(health.answering);
    } else {
        (void)end_trial();  // the caller restarts in any case
    }
}

Next VersionGuard::end_trial() {
    return trial_.has_value() ? leave(ReturnReason::User) : Next::GoOn;
}

bool VersionGuard::announce(const FileFacts& next, const Answered& before) {
    if (next.is_vendors) {
        store_.note_visit(Visit::Leaving);
    }
    write_new_record(running_, next, before);
    if (store_.save(record_)) {
        return true;
    }
    withdraw();
    return false;
}

void VersionGuard::withdraw() {
    has_record_ = false;
    store_.erase();
    if (store_.visit() == Visit::Leaving) {
        store_.note_visit(Visit::None);
    }
}

void VersionGuard::close_notice() {
    if (has_record_ && !record_.is_seen) {
        record_.is_seen = true;
        (void)store_.save(record_);
    }
}

void VersionGuard::note_answering(const Partners& answering) {
    if (!has_record_ || !has_any(in_both(record_.lost, answering))) {
        return;
    }
    record_.lost = without(record_.lost, answering);
    record_.is_seen = record_.is_seen || !has_any(record_.lost);
    (void)store_.save(record_);
}

std::uint32_t VersionGuard::seconds_left(std::uint32_t now_ms) const {
    return trial_.has_value() ? trial_->seconds_left(now_ms) : 0;
}

void VersionGuard::write_new_record(const FileFacts& from, const FileFacts& to, const Answered& before) {
    record_ = {};
    record_.from = from.version;
    record_.to = to.version;
    record_.build = to.build;
    record_.before = before;
    has_record_ = true;
}

void VersionGuard::store(Outcome outcome, ReturnReason reason) {
    record_.outcome = outcome;
    record_.reason = reason;
    (void)store_.save(record_);
}

}  // namespace ot3::update
