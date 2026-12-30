#pragma once
#include <atomic>
#include <cstdint>
using BaseType_t = int;
using UBaseType_t = unsigned;
using TickType_t = std::uint32_t;
using StackType_t = std::uint8_t;
#define pdTRUE 1
#define pdFALSE 0
#define pdPASS pdTRUE
#define pdFAIL pdFALSE
#define pdMS_TO_TICKS(ms) static_cast<TickType_t>(ms)
#define tskNO_AFFINITY 0x7FFFFFFF
#define portMAX_DELAY 0xFFFFFFFFU
// A spin lock, as in the real one. In the simulation (sim/) only one task runs at any moment and nobody ever waits
// here; with real threads (threads/) it does its work.
struct portMUX_TYPE {
    std::atomic_flag taken;
};
#define portMUX_INITIALIZER_UNLOCKED \
    {                                \
    }
inline void portENTER_CRITICAL(portMUX_TYPE* lock) {
    while (lock->taken.test_and_set(std::memory_order_acquire)) {
    }
}
inline void portEXIT_CRITICAL(portMUX_TYPE* lock) {
    lock->taken.clear(std::memory_order_release);
}
inline void portENTER_CRITICAL_ISR(portMUX_TYPE* lock) {
    portENTER_CRITICAL(lock);
}
inline void portEXIT_CRITICAL_ISR(portMUX_TYPE* lock) {
    portEXIT_CRITICAL(lock);
}
/// The tasks of the simulation have no core.
inline BaseType_t xPortGetCoreID() {
    return 0;
}
