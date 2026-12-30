#include "ot3/board/time.h"

#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace ot3::board {

std::uint32_t now_ms() {
    constexpr std::int64_t kMicrosecondsPerMs = 1000;
    return static_cast<std::uint32_t>(esp_timer_get_time() / kMicrosecondsPerMs);
}

std::uint32_t uptime_s() {
    constexpr std::int64_t kMicrosecondsPerSecond = 1'000'000;
    return static_cast<std::uint32_t>(esp_timer_get_time() / kMicrosecondsPerSecond);
}

void wait_ms(std::uint32_t milliseconds) {
    vTaskDelay(pdMS_TO_TICKS(milliseconds));
}

}  // namespace ot3::board
