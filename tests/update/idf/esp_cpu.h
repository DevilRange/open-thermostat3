#pragma once
#include <stdbool.h>
#include <stdint.h>
static inline bool esp_cpu_dbgr_is_attached(void) {
    return false;
}
static inline void* esp_cpu_get_sp(void) {
    return 0;
}
