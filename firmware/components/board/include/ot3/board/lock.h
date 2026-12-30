#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include <cstdint>

#include "ot3/board/pinned.h"

namespace ot3::board {

/// A mutex. The task that waits for it lends its priority to the one that has it.
class Lock : private Pinned {
public:
    Lock() : mutex_(xSemaphoreCreateMutexStatic(&memory_)) {}

    /// Has the lock until the end of its life, if it got it. Taken and given back by the same task.
    class [[nodiscard]] Use {
    public:
        Use(const Use&) = delete;
        Use(Use&&) = delete;
        Use& operator=(const Use&) = delete;
        Use& operator=(Use&&) = delete;
        ~Use() {
            if (mutex_ != nullptr) {
                xSemaphoreGive(mutex_);
            }
        }
        explicit operator bool() const { return mutex_ != nullptr; }

    private:
        friend class Lock;
        Use(SemaphoreHandle_t mutex, TickType_t wait)
            : mutex_(xSemaphoreTake(mutex, wait) == pdTRUE ? mutex : nullptr) {}

        SemaphoreHandle_t mutex_;
    };

    /// Waits as long as it takes.
    Use take() { return {mutex_, portMAX_DELAY}; }
    /// 0: only if nobody has it now.
    Use take_within(std::uint32_t wait_ms) { return {mutex_, pdMS_TO_TICKS(wait_ms)}; }

private:
    StaticSemaphore_t memory_{};
    SemaphoreHandle_t mutex_;
};

}  // namespace ot3::board
