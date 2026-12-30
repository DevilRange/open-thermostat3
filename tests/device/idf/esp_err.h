#pragma once
// Stand-ins for ESP-IDF 5.5.5 in this folder: same names and values as the real headers, as far as the firmware uses
// them.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
using esp_err_t = int;
#define ESP_OK 0
#define ESP_FAIL (-1)
#define ESP_ERR_NO_MEM 0x101
#define ESP_ERR_INVALID_ARG 0x102
#define ESP_ERR_INVALID_STATE 0x103
#define ESP_ERR_NOT_FOUND 0x105
#define ESP_ERR_TIMEOUT 0x107
#define ESP_ERR_INVALID_CRC 0x109
#define ESP_ERROR_CHECK(call)                                               \
    do {                                                                    \
        const esp_err_t error_of_call = (call);                             \
        if (error_of_call != ESP_OK) {                                      \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #call); \
            std::abort();                                                   \
        }                                                                   \
    } while (false)
const char* esp_err_to_name(esp_err_t error);
