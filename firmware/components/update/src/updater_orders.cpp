// What the task `OTA` does for an order: receive a file, install it, or go back to the previous version.
#include <esp_log.h>

#include <array>
#include <charconv>
#include <optional>

#include "ot3/update/file_refusal.h"
#include "ot3/update/installation.h"
#include "ot3/update_device/updater.h"
#include "quiet.h"

namespace ot3::update {

namespace {

constexpr const char* kTag = "update";
constexpr int kConflict = 409;

[[nodiscard]] FileRefusal still_on_trial(std::uint32_t seconds_left) {
    constexpr std::uint32_t kMinute = 60;
    std::array<char, 2> digits{};  // at most 10 minutes
    const char* const end = std::to_chars(digits.begin(), digits.end(), (seconds_left + kMinute - 1) / kMinute).ptr;
    FileRefusal answer{.code = "trial", .http_status = kConflict};
    (void)answer.text.append("The installed version is still on trial. Try again in ");
    (void)answer.text.append({digits.begin(), end});
    (void)answer.text.append(" minutes. Nothing was changed.");
    return answer;
}

/// A view of it.
[[nodiscard]] Refusal as_refusal(const FileRefusal& refusal) {
    return {.code = refusal.code, .http_status = refusal.http_status, .text = refusal.text.view()};
}

}  // namespace

void Updater::receive_file() {
    Upload* const upload = upload_.exchange(nullptr);
    if (upload == nullptr) {
        return;
    }
    awake_.hold();
    facts_.progress.begin();
    publish_progress();
    const bool is_taken = take_file(*upload);
    publish_progress();
    if (!needs_restart_) {
        lock_.release(LockHolder::File);
    }
    if (!is_taken) {
        // Without the lock: nothing is updated any more, however long the browser goes on sending.
        upload->finish();
    }
    awake_.release();
}

void Updater::refuse_file(Upload& upload, const Refusal& refusal) {
    facts_.progress.fail(refusal.code, now_ms());
    publish_progress();
    upload.refuse(refusal);
}

/// False: it was refused.
bool Updater::take_file(Upload& upload) {
    if (is_prepared_) {
        // The other version is about to start. Writing over it now would leave only the one that was given up.
        refuse_file(upload, kBusy);
    } else if (facts_.guard.is_on_trial()) {
        const FileRefusal answer = still_on_trial(facts_.guard.seconds_left(now_ms()));
        refuse_file(upload, as_refusal(answer));
    } else if (!is_stack_large_) {
        refuse_file(upload, kNoMemory);
    } else {
        return receive_and_install(upload);
    }
    return false;
}

/// Not inline, so that the small stack does not have to hold what only this needs.
[[gnu::noinline]] bool Updater::receive_and_install(Upload& upload) {
    Reception reception(*this, facts_.progress);
    switch (reception.run(upload, facts_.file_memory, upload.file_bytes(), facts_.thermostat)) {
        case Reception::Result::Good: {
            // An old bootloader needs the record to return, and without it nobody would learn why. Asked only now,
            // because the question writes: a refused file leaves nothing in the flash.
            if (!facts_.store.works()) {
                ESP_LOGE(kTag, "the storage does not work");
                refuse_file(upload, kNoRecord);
                break;
            }
            const bool removes_extras = upload.removes_extras();  // accept() ends the request
            upload.accept(reception.report().facts.version.view());
            install_file(reception.report().facts, removes_extras);
            return true;
        }
        case Reception::Result::BadFile: {
            const FileRefusal answer = refusal_of(reception.report(), facts_.thermostat.slot_bytes);
            refuse_file(upload, as_refusal(answer));
        } break;
        case Reception::Result::Timeout:
            refuse_file(upload, kTimeout);
            break;
        case Reception::Result::Lost:
            refuse_file(upload, kLost);
            break;
    }
    return false;
}

void Updater::install_file(const FileFacts& facts, bool removes_extras) {
    const Quiet quiet(flash_);
    facts_.previous.reset();  // its slot is being written over
    facts_.is_previous_known = true;
    publish_state();
    const bool is_installed =
        write_program(facts_.file_memory.first(facts.size), facts_.slots, *this, facts_.progress) &&
        choose_other(facts, answered(health()), facts_.slots, facts_.guard);
    if (is_installed) {
        facts_.progress.finish();
        removes_extras_ = removes_extras && facts.is_vendors;
        announce_restart();
    } else {
        ESP_LOGE(kTag, "the flash refused the new version");
        facts_.progress.fail("flash", now_ms());
    }
}

void Updater::leave_for_previous() {
    Request* const request = way_back_.exchange(nullptr);
    if (request == nullptr) {
        return;
    }
    if (!facts_.is_previous_known) {
        look_at_other();
    }
    const std::optional<FileFacts> previous = facts_.previous;
    const Quiet quiet(flash_);
    if (!is_prepared_ && previous.has_value() && ot3::update::go_back(answered(health()), facts_.slots, facts_.guard)) {
        removes_extras_ = request->removes_extras() && previous->is_vendors;
        request->accept(previous->version.view());
        announce_restart();
        return;
    }
    request->refuse(is_prepared_ ? kBusy : kNoPrevious);
    publish_state();
    lock_.release(LockHolder::GoingBack);
    request->finish();
}

/// The other version is chosen. The lock is kept, so nothing else begins before the restart.
void Updater::announce_restart() {
    facts_.announced_ms = now_ms();
    is_prepared_ = true;
    needs_restart_ = true;
}

}  // namespace ot3::update
