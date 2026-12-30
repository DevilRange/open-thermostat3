#pragma once
#include <cstddef>
#include <cstdint>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
using esp_event_base_t = const char*;
using esp_event_handler_t = void (*)(void* self, esp_event_base_t base, std::int32_t id, void* data);
#define ESP_EVENT_ANY_ID (-1)
esp_err_t esp_event_handler_register(esp_event_base_t base, std::int32_t id, esp_event_handler_t handler, void* self);
esp_err_t esp_event_post(esp_event_base_t base, std::int32_t id, const void* data, std::size_t size, TickType_t wait);
esp_err_t esp_event_loop_create_default();
