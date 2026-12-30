#pragma once
#include "FreeRTOS.h"
struct StaticSemaphore_t {
    bool taken;
    bool is_mutex;         // belongs to the task that has taken it
    void* real = nullptr;  // in threads/
};
using SemaphoreHandle_t = StaticSemaphore_t*;
SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t* memory);
SemaphoreHandle_t xSemaphoreCreateBinaryStatic(StaticSemaphore_t* memory);
BaseType_t xSemaphoreTake(SemaphoreHandle_t mutex, TickType_t wait);
BaseType_t xSemaphoreGive(SemaphoreHandle_t mutex);
