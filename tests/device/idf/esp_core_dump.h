#pragma once
#include <cstddef>
#include <cstdint>

#include "esp_err.h"
struct esp_core_dump_summary_t {
    char exc_task[16];
    std::uint32_t exc_pc;
};
esp_err_t esp_core_dump_image_check();
esp_err_t esp_core_dump_get_panic_reason(char* reason_buffer, std::size_t buffer_size);
esp_err_t esp_core_dump_get_summary(esp_core_dump_summary_t* summary);
