#include "ot3/update_device/updater.h"

#include <esp_attr.h>
#include <esp_log.h>
#include <esp_mac.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <hal/efuse_hal.h>

#include <cstdlib>

#include "crash_memory.h"
#include "ot3/board/flag.h"
#include "ot3/board/time.h"
#include "ot3/elapsed.h"
#include "quiet.h"
#include "web_self_test.h"

namespace ot3::update {

namespace {

constexpr const char* kTag = "update";
constexpr std::uint32_t kSecondMs = 1000;
constexpr std::uint32_t kWebPauseMs = 5000;  ///< between two requests to the own web server

/// Restarts that a faulty program causes. Power that fails is not its fault.
[[nodiscard]] bool was_crash() {
    switch (esp_reset_reason()) {
        case ESP_RST_PANIC:
        case ESP_RST_INT_WDT:
        case ESP_RST_TASK_WDT:
        case ESP_RST_WDT:
        case ESP_RST_CPU_LOCKUP:
            return true;
        default:
            return false;
    }
}

[[nodiscard]] Thermostat this_thermostat(std::size_t slot_bytes) {
    UnitNumber number{};
    if (esp_efuse_mac_get_default(number.data()) != ESP_OK) {
        number = {};
    }
    return {
        .slot_bytes = slot_bytes,
        .chip =
            {
                .value = static_cast<std::uint16_t>(efuse_hal_chip_revision()),
                .newest_counts = !efuse_hal_get_disable_wafer_version_major(),
            },
        .efuse_block =
            {
                .value = static_cast<std::uint16_t>(efuse_hal_blk_version()),
                .newest_counts = !efuse_hal_get_disable_blk_version_major(),
            },
        .number = number,
    };
}

}  // namespace

Updater::Facts& Updater::make_facts(Storage& storage, std::span<std::uint8_t> file_memory, StartTask start_task) {
    EXT_RAM_BSS_ATTR static std::optional<Facts> memory;
    return memory.emplace(storage, file_memory, start_task);
}

void Updater::check_start() {
    // The guard first: with a bootloader that knows no trial starts it counts them, and what crashes before is not
    // caught. So nothing that can fail stands in front of it.
    const bool is_readable = facts_.slots.read_running(facts_.running);
    const std::uint32_t crashes = early_crashes().note_start(was_crash(), facts_.running.build);
    if (facts_.guard.start(facts_.running, crashes, now_ms()) == Next::Restart) {
        ESP_LOGE(kTag, "back to the version before this one");
        esp_restart();
    }
    decide_what_starts();
    awake_.create("update");
    facts_.thermostat = this_thermostat(facts_.file_memory.size());
    if (is_readable) {
        facts_.thermostat.project = facts_.running.project.view();  // a build for the emulator takes others like it
    } else {
        ESP_LOGE(kTag, "cannot read the running program");
    }
    if (facts_.guard.is_on_trial()) {
        ESP_LOGI(kTag, "this version is on trial");
    }
    was_away_ = facts_.guard.was_away();
    is_first_start_back_ = facts_.guard.is_first_start_back();
    publish_state();
    publish_progress();
}

void Updater::start_watching() {
    if (facts_.guard.is_on_trial() && !wake_task()) {
        ESP_LOGE(kTag, "no memory to watch over the trial");
        std::abort();
    }
}

void Updater::run() {
    esp_task_wdt_add(nullptr);
    {
        const board::Lock::Use use = shared_.take();
        task_ = xTaskGetCurrentTaskHandle();
    }
    while (true) {
        esp_task_wdt_reset();
        const bool has_file = upload_ != nullptr;  // one that comes later waits for the next pass and its stack
        if (has_file && needs_large_stack() && has_handed_over()) {
            break;
        }
        do_what_is_asked(has_file);
        look_after_trial();
        restart_if_nobody_does();
        if (!may_end()) {
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(kSecondMs));
        }
        if (has_ended()) {
            break;
        }
    }
    // From here on another one may live already.
    esp_task_wdt_delete(nullptr);
    ESP_LOGI(kTag, "task ends");  // the emulator tells its stack: that function would need internal RAM in the unit
}

/// An upload has come while the task lived for something else. During a trial it is refused, which needs little.
bool Updater::needs_large_stack() const {
    return upload_ != nullptr && !is_stack_large_ && !facts_.guard.is_on_trial();
}

/// False: no memory for the large stack, so this task goes on.
bool Updater::has_handed_over() {
    const board::Lock::Use use = shared_.take();
    task_ = nullptr;
    if (begin_task(true)) {
        return true;
    }
    task_ = xTaskGetCurrentTaskHandle();
    return false;
}

bool Updater::begin_task(bool is_for_file) {
    is_stack_large_ = is_for_file;
    if (!facts_.start_task(*this, is_for_file ? kStackForFileBytes : kStackBytes)) {
        is_stack_large_ = false;
        return false;
    }
    return true;
}

bool Updater::has_orders() const {
    return looks_at_other_ || partners_answer_ || closes_notice_ || answers_away_ || upload_ != nullptr ||
           way_back_ != nullptr || (wants_restart_ && !is_prepared_);
}

/// Only for the task. A holder of the lock may be about to give it an order.
bool Updater::may_end() const {
    const LockHolder holder = lock_.holder();
    return !has_orders() && !facts_.guard.is_on_trial() && !needs_restart_ && holder != LockHolder::File &&
           holder != LockHolder::GoingBack;
}

/// Under the same lock as wake_task(): an order either is seen here or starts a new task.
bool Updater::has_ended() {
    const board::Lock::Use use = shared_.take();
    if (!may_end()) {
        return false;
    }
    task_ = nullptr;
    is_alive_ = false;
    return true;
}

bool Updater::wake_task() {
    const board::Lock::Use use = shared_.take();
    if (task_ != nullptr) {
        xTaskNotifyGive(task_);
    } else if (!is_alive_) {
        is_alive_ = begin_task(lock_.holder() == LockHolder::File);
    }
    return is_alive_;
}

void Updater::do_what_is_asked(bool has_file) {
    if (board::take(looks_at_other_) && !facts_.is_previous_known) {
        look_at_other();
    }
    if (board::take(partners_answer_)) {
        facts_.guard.note_answering(health().answering);
        publish_state();
    }
    if (board::take(closes_notice_)) {
        facts_.guard.close_notice();
        publish_state();
    }
    if (board::take(answers_away_)) {
        facts_.guard.note_away_answered();
    }
    if (has_file) {
        receive_file();
    }
    leave_for_previous();
    if (wants_restart_ && !is_prepared_) {
        const Quiet quiet(flash_);  // it may leave this version
        facts_.guard.prepare_restart(now_ms(), health());
        end_preparation();
    }
}

void Updater::receive(Upload& upload) {
    upload_ = &upload;
    wake_task();
}

void Updater::go_back(Request& request) {
    way_back_ = &request;
    wake_task();
}

void Updater::close_notice() {
    closes_notice_ = true;
    wake_task();
}

void Updater::note_away_answered() {
    was_away_ = false;
    answers_away_ = true;
    wake_task();
}

/// The main loop restarts the unit. But a version may be left just because its main loop hangs. The watchdog sees that
/// too; the way back does not rely on it alone.
void Updater::restart_if_nobody_does() {
    constexpr std::uint32_t kLongestWaitMs = 15'000;
    if (!needs_restart_ || !has_elapsed(now_ms(), facts_.announced_ms, kLongestWaitMs)) {
        return;
    }
    if (lock_.holder() == LockHolder::Stm32) {
        return;  // that chip would be left with half a program
    }
    ESP_LOGE(kTag, "the main loop does not restart the unit");
    esp_restart();
}

bool Updater::prepare_restart() {
    if (is_prepared_) {
        return true;
    }
    switch (lock_.holder()) {
        case LockHolder::File:
        case LockHolder::Stm32:
        case LockHolder::GoingBack:
            return false;
        case LockHolder::Nobody:
            if (!lock_.try_take(LockHolder::Reset)) {
                return false;
            }
            break;
        case LockHolder::Backup:
        case LockHolder::Reset:
            break;  // the one who asked for the restart
    }
    if (!needs_task_for_restart()) {
        end_preparation();
        return true;
    }
    wants_restart_ = true;
    wake_task();
    return false;
}

/// If it lives, it is asked, so that it does not write any more. If not, only a trial would need it, and then it lives.
bool Updater::needs_task_for_restart() {
    const board::Lock::Use use = shared_.take();
    return is_alive_ || facts_.guard.is_on_trial();
}

void Updater::look_after_trial() {
    if (!facts_.guard.is_on_trial()) {
        return;
    }
    const std::uint32_t now = now_ms();
    const Health told = health();
    if (!is_web_answering_ && (told.is_connected || told.is_hotspot_up) &&
        has_elapsed(now, facts_.web_asked_ms, kWebPauseMs)) {
        is_web_answering_ = is_web_server_answering();
        facts_.web_asked_ms = now_ms();
    }
    const Quiet quiet(flash_);
    if (facts_.guard.tick(now_ms(), health()) == Next::Restart) {
        ESP_LOGE(kTag, "this version did not pass its trial");
        announce_restart();
    }
    publish_state();
}

/// Offers the version in the other slot only if it could start and has not failed.
void Updater::look_at_other() {
    const Quiet quiet(flash_);
    FileFacts facts;
    const bool can_start =
        !facts_.guard.has_other_failed() && facts_.slots.read_other(facts) && facts_.slots.is_other_complete();
    facts_.previous = can_start ? std::optional(facts) : std::nullopt;
    facts_.is_previous_known = true;
    publish_state();
}

void Updater::publish_state() {
    const UpdateRecord* const last = facts_.guard.last();
    const UpdateState state{
        .installed = facts_.running,
        .is_previous_known = facts_.is_previous_known,
        .previous = facts_.previous,
        .slot_bytes = facts_.thermostat.slot_bytes,
        .trial_seconds_left = facts_.guard.seconds_left(now_ms()),
        .last = last != nullptr ? std::optional(*last) : std::nullopt,
        .returns_by_itself = facts_.guard.returns_by_itself(),
    };
    const board::Lock::Use use = shared_.take();
    facts_.state = state;
}

void Updater::publish_progress() {
    const board::Lock::Use use = shared_.take();
    facts_.shown_progress = facts_.progress;
}

bool Updater::look_for_previous() {
    if (state().is_previous_known) {
        return true;
    }
    looks_at_other_ = true;
    wake_task();
    return false;
}

UpdateState Updater::state() const {
    const board::Lock::Use use = shared_.take();
    UpdateState state = facts_.state;
    if (state.last.has_value()) {
        state.last->lost = in_both(state.last->lost, facts_.health.missing);
    }
    return state;
}

Progress::Text Updater::progress_text() const {
    Progress::Text text;
    const board::Lock::Use use = shared_.take();
    facts_.shown_progress.put_text(text);
    return text;
}

void Updater::tell(const Health& health) {
    std::uint32_t now = 0;
    {
        const board::Lock::Use use = shared_.take();
        now = board::now_ms();  // here, so that it is not before the end of an update that has just been published
        facts_.health = health;
        facts_.shown_progress.tick(now);
        if (facts_.state.last.has_value() && has_any(in_both(facts_.state.last->lost, health.answering))) {
            partners_answer_ = true;
        }
    }
    if (!has_run_long_ && now >= EarlyCrashes::kEarlyMs) {
        has_run_long_ = true;
        early_crashes().note_long_run();
    }
    note_waiting(now);
    if (has_orders() && has_elapsed(now, facts_.asked_ms, kSecondMs)) {
        facts_.asked_ms = now;
        (void)wake_task();
    }
}

Health Updater::health() const {
    const board::Lock::Use use = shared_.take();
    Health health = facts_.health;
    health.is_web_answering = is_web_answering_;
    return health;
}

std::uint32_t Updater::now_ms() {
    return board::now_ms();
}

void Updater::give_way() {
    esp_task_wdt_reset();
    publish_progress();
    vTaskDelay(1);
}

}  // namespace ot3::update
