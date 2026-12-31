#pragma once
#include <cstddef>
#include <cstdint>

#include "esp_err.h"
#define NVS_KEY_NAME_MAX_SIZE 16
#define NVS_DEFAULT_PART_NAME "nvs"
#define ESP_ERR_NVS_NOT_INITIALIZED 0x1101
#define ESP_ERR_NVS_NOT_FOUND 0x1102
#define ESP_ERR_NVS_NOT_ENOUGH_SPACE 0x1105
#define ESP_ERR_NVS_INVALID_HANDLE 0x1107
#define ESP_ERR_NVS_INVALID_LENGTH 0x110C
#define ESP_ERR_NVS_NO_FREE_PAGES 0x110D
#define ESP_ERR_NVS_VALUE_TOO_LONG 0x110E
#define ESP_ERR_NVS_NEW_VERSION_FOUND 0x1110
using nvs_handle_t = std::uint32_t;
struct nvs_stats_t {
    std::size_t used_entries;
    std::size_t free_entries;
    std::size_t available_entries;
    std::size_t total_entries;
    std::size_t namespace_count;
};
esp_err_t nvs_get_stats(const char* partition, nvs_stats_t* target);
enum nvs_open_mode_t { NVS_READONLY, NVS_READWRITE };
extern "C" {  // as in ESP-IDF; device_moving wraps these names
esp_err_t nvs_open(const char* name, nvs_open_mode_t mode, nvs_handle_t* handle);
esp_err_t nvs_open_from_partition(const char* partition, const char* name, nvs_open_mode_t mode, nvs_handle_t* handle);
using nvs_type_t = int;
esp_err_t nvs_find_key(nvs_handle_t handle, const char* key, nvs_type_t* type);
esp_err_t nvs_get_u8(nvs_handle_t handle, const char* key, std::uint8_t* value);
esp_err_t nvs_get_i32(nvs_handle_t handle, const char* key, std::int32_t* value);
esp_err_t nvs_get_u32(nvs_handle_t handle, const char* key, std::uint32_t* value);
esp_err_t nvs_get_i64(nvs_handle_t handle, const char* key, std::int64_t* value);
esp_err_t nvs_get_str(nvs_handle_t handle, const char* key, char* value, std::size_t* size);
esp_err_t nvs_get_blob(nvs_handle_t handle, const char* key, void* value, std::size_t* size);
esp_err_t nvs_set_u8(nvs_handle_t handle, const char* key, std::uint8_t value);
esp_err_t nvs_set_i32(nvs_handle_t handle, const char* key, std::int32_t value);
esp_err_t nvs_set_u32(nvs_handle_t handle, const char* key, std::uint32_t value);
esp_err_t nvs_set_i64(nvs_handle_t handle, const char* key, std::int64_t value);
esp_err_t nvs_set_str(nvs_handle_t handle, const char* key, const char* value);
esp_err_t nvs_set_blob(nvs_handle_t handle, const char* key, const void* value, std::size_t size);
esp_err_t nvs_erase_key(nvs_handle_t handle, const char* key);
esp_err_t nvs_erase_all(nvs_handle_t handle);
esp_err_t nvs_commit(nvs_handle_t handle);
void nvs_close(nvs_handle_t handle);
}
