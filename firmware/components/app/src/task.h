#pragma once

#include <esp_err.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace ot3::app {

/// Stack and control block of a task, reserved at build time.
template <std::size_t StackBytes>
struct TaskMemory {
    std::array<StackType_t, StackBytes> stack{};
    StaticTask_t control_block{};
};

struct TaskPlan {
    const char* name;
    UBaseType_t priority;
    BaseType_t core;
};

/// Starts `body(argument)`, which runs for ever.
template <std::size_t StackBytes>
void start_task(const TaskPlan& plan, TaskMemory<StackBytes>& memory, TaskFunction_t body, void* argument) {
    xTaskCreateStaticPinnedToCore(body, plan.name, StackBytes, argument, plan.priority, memory.stack.data(),
                                  &memory.control_block, plan.core);
}

/// Starts a task that is needed only for a time. `body(argument)` ends with vTaskDelete(nullptr); then the system
/// gives its stack back to the heap, so nothing may keep a pointer to it. ESP_ERR_NO_MEM if there is no memory for it.
/// Only for the tasks whose names tools/check/rules.py knows, each at one place: three of the start, and `OTA`.
[[nodiscard]] inline esp_err_t start_short_task(const TaskPlan& plan, std::uint32_t stack_bytes, TaskFunction_t body,
                                                void* argument, std::optional<BaseType_t> other_core = {}) {
    const BaseType_t result = xTaskCreatePinnedToCore(body, plan.name, stack_bytes, argument, plan.priority, nullptr,
                                                      other_core.value_or(plan.core));
    return result == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

}  // namespace ot3::app
