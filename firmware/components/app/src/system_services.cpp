#include "system_services.h"

#include <driver/gpio.h>
#include <esp_app_desc.h>
#include <esp_err.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_ota_ops.h>
#include <esp_pm.h>
#include <esp_system.h>
#include <esp_task_wdt.h>

#include <array>
#include <cstdint>
#include <iterator>

#include "ot3/board/pins.h"
#include "ot3/board/require.h"

namespace ot3::app {
namespace {

esp_err_t configure(bool may_sleep) {
    constexpr int kClockMhz = 240;
    const esp_pm_config_t config{.max_freq_mhz = kClockMhz, .min_freq_mhz = kClockMhz, .light_sleep_enable = may_sleep};
    return esp_pm_configure(&config);
}

/// Every tag of ours with an ESP_LOGI; tools/check/rules.py compares. "wifi" is not here: ESP-IDF's library uses it.
constexpr std::array kOwnTags = {
    "OT", "burner", "emulator", "hybrid", "start", "stm-update", "stm32", "update", "watch", "weather", "wifi-link",
};

}  // namespace

void show_own_log_lines() {
    for (const char* tag : kOwnTags) {
        esp_log_level_set(tag, ESP_LOG_INFO);
    }
}

void log_version_and_memory() {
    const esp_app_desc_t& description = *esp_app_get_description();
    ESP_LOGI("start", "Open Thermostat 3, version %s of %s %s with ESP-IDF %s, in %s", std::data(description.version),
             std::data(description.date), std::data(description.time), std::data(description.idf_ver),
             std::data(esp_ota_get_running_partition()->label));
    // Memory for DMA is a part of the internal one, and small allocations use it up first.
    multi_heap_info_t dma{};
    heap_caps_get_info(&dma, MALLOC_CAP_DMA);
    ESP_LOGI("start", "free internal memory %lu bytes; for DMA %lu, largest piece %lu, lowest %lu",
             static_cast<unsigned long>(esp_get_free_internal_heap_size()),
             static_cast<unsigned long>(dma.total_free_bytes), static_cast<unsigned long>(dma.largest_free_block),
             static_cast<unsigned long>(dma.minimum_free_bytes));
}

void watchdog::start() {
    constexpr std::uint32_t kTimeoutMs = 30'000;
    constexpr std::uint32_t kIdleTasksOfBothCores = 0b11;
    const esp_task_wdt_config_t config{
        .timeout_ms = kTimeoutMs,
        .idle_core_mask = kIdleTasksOfBothCores,
        .trigger_panic = true,
    };
    board::require(esp_task_wdt_reconfigure(&config));
}

void watchdog::join() {
    board::require(esp_task_wdt_add(nullptr));
}

void watchdog::report() {
    static_cast<void>(esp_task_wdt_reset());
}

void PowerManagement::start(bool may_sleep) {
    board::require(configure(may_sleep));
    may_sleep_ = may_sleep;
    for (const gpio_num_t pin : {board::pins::kPanelSelect, board::pins::kI2cData, board::pins::kI2cClock}) {
        board::require(gpio_sleep_sel_dis(pin));  // keeps its level in light sleep
    }
}

void PowerManagement::follow(bool may_sleep) {
    if (may_sleep == may_sleep_) {
        return;
    }
    may_sleep_ = may_sleep;
    if (const esp_err_t result = configure(may_sleep); result != ESP_OK) {
        ESP_LOGW("power", "the setting for light sleep has no effect: %s", esp_err_to_name(result));
    }
}

}  // namespace ot3::app
