#include "emulated_watch.h"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <array>
#include <cinttypes>
#include <cstdint>

#include "web_part.h"

namespace ot3::network {

namespace {

constexpr std::int64_t kReportUs = 5'000'000;
constexpr std::int64_t kUsPerMs = 1000;

/// Since the last report.
struct Longest {
    std::int64_t pass_us = 0;  ///< from one call to the next, so the pause of the main loop is in it
    std::int64_t web_us = 0;   ///< the part of the web server
};

void report(const Longest& longest) {
    TaskHandle_t server = xTaskGetHandle("httpd");
    const unsigned stack = server == nullptr ? 0U : static_cast<unsigned>(uxTaskGetStackHighWaterMark(server));
    multi_heap_info_t memory{};
    heap_caps_get_info(&memory, MALLOC_CAP_INTERNAL);
    ESP_LOGI("watch",
             "longest pass %" PRId64 " ms, web %" PRId64
             " ms; internal memory: %zu left, lowest %zu, block %zu; stack %u",
             longest.pass_us / kUsPerMs, longest.web_us / kUsPerMs, memory.total_free_bytes, memory.minimum_free_bytes,
             memory.largest_free_block, stack);
}

unsigned never_used_bytes(TaskHandle_t task) {
    return task == nullptr ? 0U : static_cast<unsigned>(uxTaskGetStackHighWaterMark(task));
}

/// The task of the update lives only at times and that of the weather begins late, so in every pass, whenever a figure
/// changes. Not in the tasks themselves: the function that measures lies in internal RAM, which has no room for it.
/// If a task ends between the two calls, its figure can be wrong: stopping the scheduler would stop only this core.
void tell_stacks() {
    struct Watched {
        const char* task;
        unsigned told;
    };
    static auto all = std::to_array<Watched>({{.task = "OTA", .told = 0}, {.task = "weather", .told = 0}});
    for (Watched& watched : all) {
        const unsigned left = never_used_bytes(xTaskGetHandle(watched.task));
        if (left != watched.told) {
            watched.told = left;
            ESP_LOGI("watch", "stack of %s: %u bytes never used", watched.task, left);
        }
    }
}

}  // namespace

void watched_pass_web() {
    static std::int64_t called_us = esp_timer_get_time();
    static std::int64_t reported_us = called_us;
    static Longest longest;
    const std::int64_t begun_us = esp_timer_get_time();
    pass_web();
    longest.pass_us = std::max(longest.pass_us, begun_us - called_us);
    longest.web_us = std::max(longest.web_us, esp_timer_get_time() - begun_us);
    called_us = begun_us;
    tell_stacks();
    if (begun_us - reported_us >= kReportUs) {
        report(longest);
        longest = {};
        reported_us = begun_us;
    }
}

}  // namespace ot3::network
