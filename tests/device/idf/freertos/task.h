#pragma once
#include "FreeRTOS.h"
using TaskHandle_t = void*;
using TaskFunction_t = void (*)(void*);
struct StaticTask_t {
    void* unused;
};
TaskHandle_t xTaskCreateStaticPinnedToCore(TaskFunction_t body, const char* name, std::uint32_t stack_bytes,
                                           void* argument, UBaseType_t priority, StackType_t* stack, StaticTask_t* task,
                                           BaseType_t core);
BaseType_t xTaskCreatePinnedToCore(TaskFunction_t body, const char* name, std::uint32_t stack_bytes, void* argument,
                                   UBaseType_t priority, TaskHandle_t* task, BaseType_t core);
void vTaskDelete(TaskHandle_t task);
void vTaskPrioritySet(TaskHandle_t task, UBaseType_t priority);
void vTaskDelay(TickType_t ticks);
TaskHandle_t xTaskGetCurrentTaskHandle();
TaskHandle_t xTaskGetHandle(const char* name);
std::uint32_t uxTaskGetStackHighWaterMark(TaskHandle_t task);
BaseType_t xTaskNotifyGive(TaskHandle_t task);
std::uint32_t ulTaskNotifyTake(BaseType_t clear, TickType_t wait);
