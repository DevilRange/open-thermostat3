// The reduced start of a version that crashes again and again and has no other one to go back to (design decision 68).
#include <esp_attr.h>
#include <esp_log.h>
#include <esp_system.h>

#include "crash_memory.h"
#include "ot3/board/time.h"
#include "ot3/elapsed.h"
#include "ot3/update_device/updater.h"

namespace ot3::update {

namespace {

constexpr const char* kTag = "update";
constexpr std::uint32_t kMinuteMs = 60'000;

}  // namespace

EarlyCrashes early_crashes() {
    RTC_NOINIT_ATTR static EarlyCrashes::Memory memory;
    return EarlyCrashes(memory);
}

/// This version goes on. If it has crashed too often, it does so with fewer parts.
void Updater::decide_what_starts() {
    early_crashes().decide(facts_.guard.is_on_trial(), facts_.reduced_start);
    is_reduced_ = early_crashes().is_reduced();
    if (!is_reduced_) {
        return;
    }
    leaves_out_network_ = early_crashes().leaves_out_network();
    facts_.reduced_wait_ms = early_crashes().wait_ms(facts_.reduced_start);
    ESP_LOGW(kTag, "reduced start%s after crashes (reason of the last restart: %d), for %u min",
             leaves_out_network_ ? " without network" : "", static_cast<int>(esp_reset_reason()),
             static_cast<unsigned>(facts_.reduced_wait_ms / kMinuteMs));
}

/// The minutes stand where a crash does not reach them, so that it does not begin the wait anew.
void Updater::note_waiting(std::uint32_t now) {
    if (is_reduced_ && has_elapsed(now, facts_.minute_ms, kMinuteMs)) {
        facts_.minute_ms += kMinuteMs;
        early_crashes().note_waited_minute();
    }
}

std::uint32_t Updater::reduced_ms_left() const {
    const std::uint32_t now = board::now_ms();
    return is_reduced_ && now < facts_.reduced_wait_ms ? facts_.reduced_wait_ms - now : 0;
}

bool Updater::is_try_due() const {
    return is_reduced_ && reduced_ms_left() == 0 && lock_.holder() == LockHolder::Nobody;
}

void Updater::end_preparation() {
    if (is_reduced_ && reduced_ms_left() == 0 && !needs_restart_) {
        early_crashes().note_try();
    }
    is_prepared_ = true;
}

}  // namespace ot3::update
