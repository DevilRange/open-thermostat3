#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <atomic>
#include <cstdint>

#include "ot3/board/lock.h"
#include "ot3/board/pinned.h"

namespace ot3::app {

/// Lets another task have something done by the main loop, because only the main loop may touch the settings.
class JobDesk : private board::Pinned {
public:
    using Call = void (*)(void* job);

    /// The calling task is the main loop. Before any other task can come.
    void open() { owner_ = xTaskGetCurrentTaskHandle(); }

    /// Waits until the main loop has called `call(job)`. False if it did not come to it in time: then the call has not
    /// happened and never will, so `job` may go.
    [[nodiscard]] bool have_done(Call call, void* job);

    /// In every pass of the main loop: does the job that waits, if there is one.
    void work();

private:
    board::Lock turn_;      // the tasks wait for it; the one that has it has the job below
    board::Lock job_lock_;  // for the job; held while it runs
    Call call_ = nullptr;   // nothing to do
    void* job_ = nullptr;
    StaticSemaphore_t done_memory_{};
    SemaphoreHandle_t done_ = xSemaphoreCreateBinaryStatic(&done_memory_);
    std::atomic<TaskHandle_t> owner_ = nullptr;
};

}  // namespace ot3::app
