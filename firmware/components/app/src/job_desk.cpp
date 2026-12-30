#include "job_desk.h"

namespace ot3::app {

bool JobDesk::have_done(Call call, void* job) {
    constexpr std::uint32_t kLongestWaitMs = 10'000;  // well below the 30 s of the watchdog
    if (xTaskGetCurrentTaskHandle() == owner_.load()) {
        call(job);
        return true;
    }
    const board::Lock::Use turn = turn_.take_within(kLongestWaitMs);
    if (!turn) {
        return false;
    }
    {
        const board::Lock::Use use = job_lock_.take();
        call_ = call;
        job_ = job;
    }
    if (xSemaphoreTake(done_, pdMS_TO_TICKS(kLongestWaitMs)) == pdTRUE) {
        return true;
    }
    const board::Lock::Use use = job_lock_.take();  // waits for the end of a job that has begun at the last moment
    if (call_ != nullptr) {
        call_ = nullptr;
        return false;
    }
    static_cast<void>(xSemaphoreTake(done_, 0));
    return true;
}

void JobDesk::work() {
    const board::Lock::Use use = job_lock_.take();
    if (call_ != nullptr) {
        call_(job_);
        call_ = nullptr;
        static_cast<void>(xSemaphoreGive(done_));
    }
}

}  // namespace ot3::app
