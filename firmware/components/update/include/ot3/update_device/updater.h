#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>

#include "ot3/board/awake_lock.h"
#include "ot3/board/lock.h"
#include "ot3/board/pinned.h"
#include "ot3/storage.h"
#include "ot3/update/early_crashes.h"
#include "ot3/update/firmware_file.h"
#include "ot3/update/progress.h"
#include "ot3/update/quiet_flash.h"
#include "ot3/update/state_text.h"
#include "ot3/update/update_lock.h"
#include "ot3/update/version_guard.h"
#include "ot3/update_device/idf_slots.h"
#include "ot3/update_device/orders.h"
#include "ot3/update_device/upload.h"

namespace ot3::update {

/// Receives, checks and installs a firmware file, and watches over a new version (F08). Slots, record and guard belong
/// to check_start() and after that to the task `OTA` alone; the others give it an order or read a copy. The task lives
/// only while there is something to do: during a trial and for an order. So its stack is not missing in the internal
/// memory all the time.
class Updater final : public Orders, private board::Pinned, private Pace {
public:
    static constexpr std::uint32_t kPauseBeforeRestartMs = 2500;  ///< so that the page sees the end

    /// For the task. Only to receive and write a file it gets the large one, with room for a sector of 4 KB.
    static constexpr std::uint32_t kStackBytes = 6'144;
    static constexpr std::uint32_t kStackForFileBytes = 12'288;
    /// Starts a task that calls run() and then ends. False if there is no memory for it.
    using StartTask = bool (*)(Updater& updater, std::uint32_t stack_bytes);

    /// storage: the namespace "ot3-update", for this object only. file_memory: as long as a slot.
    Updater(Storage& storage, std::span<std::uint8_t> file_memory, StartTask start_task,
            const ReducedStart& reduced_start = {})
        : facts_(make_facts(storage, file_memory, start_task)) {
        facts_.reduced_start = reduced_start;
    }

    /// At every start, as soon as the flash storage is open and before anything that could crash. Does not return if
    /// the version before this one has to run.
    void check_start();
    /// After check_start(), as soon as the watchdog runs: starts the task if this version is on trial. If there is no
    /// memory for it, it crashes, so that the version before returns.
    void start_watching();
    /// The body of the task `OTA`: returns when nothing is left to do.
    void run();

    // For the main loop
    /// In every pass. is_web_answering is found out here and needs no value. Starts the task for what is still to do.
    void tell(const Health& health);
    /// Another version was chosen: restart after kPauseBeforeRestartMs. Stays true.
    [[nodiscard]] bool needs_restart() const { return needs_restart_; }
    /// With needs_restart(): the vendor's version is next, and the user wants no settings of ours to stay.
    [[nodiscard]] bool removes_extras() const { return removes_extras_; }
    /// This version has crashed again and again, so this start leaves out what is most likely the cause (design
    /// decision 68). Known after check_start(), the same until the restart.
    [[nodiscard]] bool is_reduced() const { return is_reduced_; }
    /// A reduced start that leaves out the network too, because one with it has crashed early as well.
    [[nodiscard]] bool leaves_out_network() const { return leaves_out_network_; }
    /// Until everything is tried again. 0 in a full start.
    [[nodiscard]] std::uint32_t reduced_ms_left() const;
    /// The time is over, and nothing speaks against the restart that tries everything again.
    [[nodiscard]] bool is_try_due() const;
    /// Before every restart, in every pass until it says true: waits for the end of an update and ends a trial.
    [[nodiscard]] bool prepare_restart();
    /// Every write to the settings stands between these two. False: later, the flash is needed for a program now. Never
    /// false any more once prepare_restart() has said true.
    [[nodiscard]] bool try_begin_saving() { return flash_.try_begin_writing(); }
    void end_saving() { flash_.end_writing(); }

    // For every task
    [[nodiscard]] UpdateLock& lock() override { return lock_; }
    [[nodiscard]] bool make_ready() override { return wake_task(); }
    void receive(Upload& upload) override;
    void go_back(Request& request) override;
    void close_notice() override;
    [[nodiscard]] bool look_for_previous() override;
    [[nodiscard]] UpdateState state() const override;
    [[nodiscard]] Progress::Text progress_text() const override;
    /// This version came from outside, so settings may act again that the vendor's did not know (F11, B2).
    [[nodiscard]] bool was_away() const { return was_away_; }
    void note_away_answered();
    /// The same, but only in the first start back: for what has to be forgotten once. Known after check_start().
    [[nodiscard]] bool is_first_start_back() const { return is_first_start_back_; }

private:
    class Quiet;
    /// Plain data, in the PSRAM because the internal memory is short. No interrupt uses it.
    struct Facts {
        // Given by make_facts(), in this order; everything else begins as it stands here
        std::reference_wrapper<Storage> storage;
        std::span<std::uint8_t> file_memory;  ///< only for the task
        StartTask start_task;                 ///< under the lock shared_

        // Only for the task
        IdfSlots slots;
        RecordStore store{storage};
        VersionGuard guard{slots, store};
        /// Nothing is known before check_start().
        Thermostat thermostat{.slot_bytes = 0, .chip = {}, .efuse_block = {}, .number = {}};
        FileFacts running;
        bool is_previous_known = false;
        std::optional<FileFacts> previous;
        Progress progress;
        std::uint32_t web_asked_ms = 0;
        std::uint32_t announced_ms = 0;  ///< the restart, if needs_restart_

        // Only for the main loop
        ReducedStart reduced_start;
        std::uint32_t reduced_wait_ms = 0;  ///< what this start still has to wait
        std::uint32_t minute_ms = 0;        ///< of that, noted so far
        std::uint32_t asked_ms = 0;         ///< for the task, because of an open order

        // Under the lock shared_
        /// Until the main loop has reported once, nothing works.
        Health health{
            .control_passes = 0,
            .is_storage_working = false,
            .has_stm32_answered = false,
            .has_network = false,
            .is_connected = false,
            .is_hotspot_up = false,
            .is_web_answering = false,
            .answering = {.boiler = false, .room = false},
            .missing = {.boiler = false, .room = false},
        };
        UpdateState state{
            .installed = {},
            .is_previous_known = false,
            .previous = {},
            .slot_bytes = 0,
            .trial_seconds_left = 0,
            .last = {},
            .returns_by_itself = false,
        };
        Progress shown_progress;
    };

    [[nodiscard]] static Facts& make_facts(Storage& storage, std::span<std::uint8_t> file_memory, StartTask start_task);

    void decide_what_starts();
    /// In every pass.
    void note_waiting(std::uint32_t now);
    /// Starts it if it has ended. False if there is no memory for it.
    bool wake_task();
    /// Under the lock shared_.
    [[nodiscard]] bool begin_task(bool is_for_file);
    [[nodiscard]] bool needs_large_stack() const;
    [[nodiscard]] bool has_handed_over();
    [[nodiscard]] bool has_orders() const;
    [[nodiscard]] bool may_end() const;
    [[nodiscard]] bool has_ended();
    [[nodiscard]] bool needs_task_for_restart();
    void end_preparation();
    void do_what_is_asked(bool has_file);
    void receive_file();
    bool take_file(Upload& upload);
    bool receive_and_install(Upload& upload);
    void refuse_file(Upload& upload, const Refusal& refusal);
    void install_file(const FileFacts& facts, bool removes_extras);
    void leave_for_previous();
    void announce_restart();
    void restart_if_nobody_does();
    void look_after_trial();
    void look_at_other();
    void publish_state();
    void publish_progress();
    [[nodiscard]] Health health() const;

    // Pace
    [[nodiscard]] std::uint32_t now_ms() override;
    void give_way() override;

    Facts& facts_;
    // Only for the task
    board::AwakeLock awake_;
    bool is_web_answering_ = false;

    UpdateLock lock_;
    QuietFlash flash_;

    // Under the lock shared_
    bool is_alive_ = false;        ///< from its start until it has found nothing more to do
    TaskHandle_t task_ = nullptr;  ///< a little shorter
    bool is_stack_large_ = false;  ///< changes only before a task starts, so that one may read it without the lock

    bool has_run_long_ = false;  ///< only for the main loop

    // What the others ask of the task
    std::atomic<bool> looks_at_other_ = false;
    std::atomic<bool> partners_answer_ = false;
    std::atomic<Upload*> upload_ = nullptr;
    std::atomic<Request*> way_back_ = nullptr;
    std::atomic<bool> closes_notice_ = false;
    std::atomic<bool> answers_away_ = false;
    std::atomic<bool> wants_restart_ = false;

    std::atomic<bool> removes_extras_ = false;  ///< written before needs_restart_
    std::atomic<bool> needs_restart_ = false;
    std::atomic<bool> is_prepared_ = false;
    std::atomic<bool> was_away_ = false;
    // Written before any other task runs
    bool is_first_start_back_ = false;
    bool is_reduced_ = false;
    bool leaves_out_network_ = false;

    mutable board::Lock shared_;
};

}  // namespace ot3::update
