#pragma once
#include <cstddef>

#include "FreeRTOS.h"
struct StaticQueue_t {
    std::uint8_t* memory;
    std::size_t length;
    std::size_t item_size;
    std::size_t first;
    std::size_t count;
    void* real = nullptr;  // in threads/
};
using QueueHandle_t = StaticQueue_t*;
QueueHandle_t xQueueCreateStatic(UBaseType_t length, UBaseType_t item_size, std::uint8_t* memory, StaticQueue_t* queue);
BaseType_t xQueueSend(QueueHandle_t queue, const void* item, TickType_t wait);
BaseType_t xQueueReceive(QueueHandle_t queue, void* item, TickType_t wait);
