#include "ot3/board/require.h"

#include <esp_log.h>

#include <cstdlib>

namespace ot3::board {

void require(esp_err_t result, std::source_location where) {
    if (result != ESP_OK) {
        ESP_LOGE("fatal", "%s:%u: %s", where.file_name(), static_cast<unsigned>(where.line()), esp_err_to_name(result));
        std::abort();
    }
}

}  // namespace ot3::board
