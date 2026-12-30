#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <array>
#include <atomic>
#include <cstdint>

#include "ot3/board/pinned.h"
#include "ot3/board/stm_link.h"
#include "ot3/stm_messages.h"

namespace ot3::app {

/// What the OpenTherm task runs: link and control. BoilerPart in the firmware, others in tests.
class BoilerWork {
public:
    BoilerWork(const BoilerWork&) = delete;
    BoilerWork(BoilerWork&&) = delete;
    BoilerWork& operator=(const BoilerWork&) = delete;
    BoilerWork& operator=(BoilerWork&&) = delete;

    virtual void take_answer(std::uint32_t now_ms, const link::OpenThermAnswer& answer) = 0;
    struct Pass {
        bool send = false;
        std::uint32_t word = 0;  ///< for the boiler, if `send`
        std::uint32_t sleep_ms = 0;
    };
    [[nodiscard]] virtual Pass pass(std::uint32_t now_ms) = 0;

protected:
    BoilerWork() = default;
    ~BoilerWork() = default;
};

/// The task `OT`: asks the boiler, day and night, whatever the other tasks do. It shares no data with them; answers of
/// the STM32 come through a queue from the main loop, which owns the UART's receiving side.
class BoilerTask : private board::Pinned {
public:
    BoilerTask(board::StmLink& stm, BoilerWork& work) : stm_(stm), work_(work) {}

    /// Runs in the task `OT Init`.
    void set_up();
    [[nodiscard]] bool is_ready() const { return ready_; }
    /// From the main loop. If the queue is full the answer is lost, as if the boiler had not answered.
    void hand_over(std::uint32_t now_ms, const link::OpenThermAnswer& answer);

private:
    struct Entry {
        std::uint32_t arrived_ms = 0;
        link::OpenThermAnswer answer;
    };
    static constexpr std::size_t kQueueEntries = 8;

    [[noreturn]] void run();
    /// The STM32 gets its time from the release of its reset on. The main task releases it at a moment that depends on
    /// how long the network takes to start, so the start of this task says nothing about it.
    void wait_for_stm32() const;

    board::StmLink& stm_;
    BoilerWork& work_;
    std::atomic<bool> ready_ = false;
    StaticQueue_t queue_control_{};
    std::array<std::uint8_t, kQueueEntries * sizeof(Entry)> queue_memory_{};
    QueueHandle_t queue_ = nullptr;
};

}  // namespace ot3::app
