#pragma once
#include <cstdarg>
#include <cstdio>
using vprintf_like_t = int (*)(const char* format, std::va_list values);
vprintf_like_t esp_log_set_vprintf(vprintf_like_t function);
#define OT3_FAKE_LOG(letter, tag, format, ...) std::printf(letter " %s: " format "\n", tag __VA_OPT__(, ) __VA_ARGS__)
enum esp_log_level_t { ESP_LOG_NONE, ESP_LOG_ERROR, ESP_LOG_WARN, ESP_LOG_INFO };
void esp_log_level_set(const char* tag, esp_log_level_t level);
esp_log_level_t esp_log_level_get(const char* tag);
#define ESP_LOGE(tag, format, ...) OT3_FAKE_LOG("E", tag, format, __VA_ARGS__)
#define ESP_LOGW(tag, format, ...) OT3_FAKE_LOG("W", tag, format, __VA_ARGS__)
#define ESP_LOGI(tag, format, ...) OT3_FAKE_LOG("I", tag, format, __VA_ARGS__)
