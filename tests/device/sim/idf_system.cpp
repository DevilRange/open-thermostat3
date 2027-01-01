// Simulated ESP-IDF and FreeRTOS functions: tasks, locks, power, watchdog. Each hardware call is recorded with the
// names and fields of specs/vectors/05e-*.json. The variants with memory of the caller are recorded under the
// original's names.
#include <esp_app_desc.h>
#include <esp_core_dump.h>
#include <esp_mac.h>
#include <esp_ota_ops.h>
#include <esp_pm.h>
#include <esp_rom_sys.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <algorithm>
#include <array>
#include <list>
#include <string>

#include "sim/board.h"
#include "sim/kernel.h"

using ot3::sim::Kernel;
using ot3::sim::Value;

struct esp_pm_lock {
    std::string name;
};

namespace {

std::optional<std::uint32_t> limit(TickType_t wait) {
    return wait == portMAX_DELAY ? std::nullopt : std::optional<std::uint32_t>(wait);
}

const char* lock_type_name(esp_pm_lock_type_t type) {
    return type == ESP_PM_NO_LIGHT_SLEEP ? "no_light_sleep" : "other";
}

}  // namespace

std::int64_t esp_timer_get_time() {
    return static_cast<std::int64_t>(Kernel::current().timer_us());
}

TaskHandle_t xTaskCreateStaticPinnedToCore(TaskFunction_t body, const char* name, std::uint32_t stack_bytes,
                                           void* argument, UBaseType_t priority, StackType_t* /*stack*/,
                                           StaticTask_t* /*task*/, BaseType_t core) {
    if (ot3::sim::Board::current().hangs_task(name)) {
        body = [](void* /*argument*/) {
            constexpr std::uint32_t kHourMs = 3'600'000;
            Kernel::current().sleep_ms(kHourMs);
        };
    }
    const Value core_value = core == tskNO_AFFINITY ? Value(nullptr) : Value(static_cast<long long>(core));
    Kernel::current().record("xTaskCreatePinnedToCore",
                             {{"name", name}, {"stack", stack_bytes}, {"priority", priority}, {"core", core_value}});
    return &Kernel::current().create_task(name, static_cast<int>(priority), [body, argument] { body(argument); });
}

BaseType_t xTaskCreatePinnedToCore(TaskFunction_t body, const char* name, std::uint32_t stack_bytes, void* argument,
                                   UBaseType_t priority, TaskHandle_t* /*task*/, BaseType_t core) {
    if (ot3::sim::Board::current().refuses_task(name, Kernel::current().now_ms())) {
        return pdFAIL;
    }
    xTaskCreateStaticPinnedToCore(body, name, stack_bytes, argument, priority, nullptr, nullptr, core);
    return pdPASS;
}

void vTaskDelete(TaskHandle_t /*task*/) {
    Kernel::current().record("vTaskDelete", {{"name", Kernel::current().running()->name}});
    Kernel::current().end_task();
}

TaskHandle_t xTaskGetCurrentTaskHandle() {
    return Kernel::current().running();
}

/// Only of the calling task.
void vTaskPrioritySet(TaskHandle_t /*task*/, UBaseType_t priority) {
    Kernel::current().record("vTaskPrioritySet", {{"priority", priority}});
    Kernel::current().running()->priority = static_cast<int>(priority);
}

void vTaskDelay(TickType_t ticks) {
    Kernel::current().record("vTaskDelay", {{"ms", ticks}});
    Kernel::current().sleep_ms(ticks);
}

BaseType_t xTaskNotifyGive(TaskHandle_t task) {
    ++static_cast<ot3::sim::Task*>(task)->notifications;
    Kernel::current().let_others_run();
    return pdTRUE;
}

std::uint32_t ulTaskNotifyTake(BaseType_t clear, TickType_t wait) {
    ot3::sim::Task& self = *Kernel::current().running();
    if (self.notifications == 0) {
        (void)Kernel::current().wait_for([&self] { return self.notifications > 0; }, limit(wait));
    }
    const std::uint32_t count = self.notifications;
    self.notifications = clear == pdTRUE || count == 0 ? 0 : count - 1;
    return count;
}

SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t* memory) {
    Kernel::current().record("xSemaphoreCreateMutex");
    memory->taken = false;
    memory->is_mutex = true;
    return memory;
}

SemaphoreHandle_t xSemaphoreCreateBinaryStatic(StaticSemaphore_t* memory) {
    memory->taken = true;  // nobody has given it yet
    memory->is_mutex = false;
    return memory;
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t mutex, TickType_t wait) {
    if (mutex->taken && !Kernel::current().wait_for([mutex] { return !mutex->taken; }, limit(wait))) {
        return pdFALSE;
    }
    mutex->taken = true;
    if (auto* const task = Kernel::current().running(); task != nullptr && mutex->is_mutex) {
        ++task->mutexes;
    }
    return pdTRUE;
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t mutex) {
    mutex->taken = false;
    if (auto* const task = Kernel::current().running(); task != nullptr && mutex->is_mutex) {
        --task->mutexes;
    }
    Kernel::current().let_others_run();
    Kernel::current().lock_was_given_back();
    return pdTRUE;
}

QueueHandle_t xQueueCreateStatic(UBaseType_t length, UBaseType_t item_size, std::uint8_t* memory,
                                 StaticQueue_t* queue) {
    Kernel::current().record("xQueueCreate", {{"length", length}, {"item_size", item_size}});
    *queue = {.memory = memory, .length = length, .item_size = item_size, .first = 0, .count = 0};
    return queue;
}

BaseType_t xQueueSend(QueueHandle_t queue, const void* item, TickType_t wait) {
    if (queue->count == queue->length &&
        !Kernel::current().wait_for([queue] { return queue->count < queue->length; }, limit(wait))) {
        return pdFALSE;
    }
    const std::size_t place = (queue->first + queue->count) % queue->length;
    std::copy_n(static_cast<const std::uint8_t*>(item), queue->item_size, queue->memory + (place * queue->item_size));
    ++queue->count;
    Kernel::current().let_others_run();
    return pdTRUE;
}

BaseType_t xQueueReceive(QueueHandle_t queue, void* item, TickType_t wait) {
    if (queue->count == 0 && !Kernel::current().wait_for([queue] { return queue->count > 0; }, limit(wait))) {
        return pdFALSE;
    }
    std::copy_n(queue->memory + (queue->first * queue->item_size), queue->item_size, static_cast<std::uint8_t*>(item));
    queue->first = (queue->first + 1) % queue->length;
    --queue->count;
    return pdTRUE;
}

esp_err_t esp_pm_configure(const void* config) {
    const auto& values = *static_cast<const esp_pm_config_t*>(config);
    Kernel::current().record("esp_pm_configure", {{"max_freq_mhz", values.max_freq_mhz},
                                                  {"min_freq_mhz", values.min_freq_mhz},
                                                  {"light_sleep_enable", values.light_sleep_enable ? 1 : 0}});
    return ESP_OK;
}

esp_err_t esp_pm_lock_create(esp_pm_lock_type_t type, int /*argument*/, const char* name,
                             esp_pm_lock_handle_t* handle) {
    static std::list<esp_pm_lock> locks;
    Kernel::current().record("esp_pm_lock_create", {{"type", lock_type_name(type)}, {"name", name}});
    *handle = &locks.emplace_back(name);
    return ESP_OK;
}

esp_err_t esp_pm_lock_acquire(esp_pm_lock_handle_t handle) {
    if (handle == nullptr) {
        return ESP_ERR_INVALID_ARG;
    }
    Kernel::current().record("esp_pm_lock_acquire", {{"name", handle->name}});
    return ESP_OK;
}

esp_err_t esp_pm_lock_release(esp_pm_lock_handle_t handle) {
    if (handle == nullptr) {
        return ESP_ERR_INVALID_ARG;
    }
    Kernel::current().record("esp_pm_lock_release", {{"name", handle->name}});
    return ESP_OK;
}

esp_err_t esp_sleep_enable_uart_wakeup(int uart) {
    Kernel::current().record("esp_sleep_enable_uart_wakeup", {{"uart", uart}});
    return ESP_OK;
}

esp_err_t esp_sleep_enable_gpio_wakeup() {
    Kernel::current().record("esp_sleep_enable_gpio_wakeup");
    return ESP_OK;
}

esp_err_t esp_task_wdt_reconfigure(const esp_task_wdt_config_t* config) {
    Kernel::current().record("esp_task_wdt_reconfigure", {{"timeout_ms", config->timeout_ms},
                                                          {"idle_core_mask", config->idle_core_mask},
                                                          {"trigger_panic", config->trigger_panic ? 1 : 0}});
    return ESP_OK;
}

esp_err_t esp_task_wdt_add(TaskHandle_t /*task*/) {
    Kernel::current().record("esp_task_wdt_add", {{"watched", Kernel::current().running()->name}});
    return ESP_OK;
}

esp_err_t esp_task_wdt_delete(TaskHandle_t /*task*/) {
    Kernel::current().record("esp_task_wdt_delete", {{"watched", Kernel::current().running()->name}});
    return ESP_OK;
}

esp_err_t esp_task_wdt_reset() {
    Kernel::current().record("esp_task_wdt_reset", {{"watched", Kernel::current().running()->name}});
    return ESP_OK;
}

void esp_restart() {
    Kernel::current().record("esp_restart");
    Kernel::current().end_task();
}

std::uint32_t esp_get_free_internal_heap_size() {
    return 0;
}

const esp_app_desc_t* esp_app_get_description() {
    static const esp_app_desc_t description{.version = "simulated", .date = "-", .time = "-", .idf_ver = "simulated"};
    return &description;
}

esp_reset_reason_t esp_reset_reason() {
    auto& board = ot3::sim::Board::current();
    const bool restarted = board.new_version();  // an update ends with a restart
    const esp_reset_reason_t reason = board.last_run() ? static_cast<esp_reset_reason_t>(board.last_run()->reset_reason)
                                      : restarted      ? ESP_RST_SW
                                                       : ESP_RST_POWERON;
    if (board.asks_first_for_reset_reason()) {
        return reason;  // the trial of a new version; the original asks only once
    }
    Kernel::current().record("esp_reset_reason", {{"result", restarted ? "restart" : "power on"}});
    if (const std::uint32_t delay_ms = board.start_delay_ms(); delay_ms > 0) {
        Kernel::current().sleep_ms(delay_ms);  // the last call before the start of the UART
    }
    return reason;
}

soc_reset_reason_t esp_rom_get_reset_reason(int /*core*/) {
    const auto& last_run = ot3::sim::Board::current().last_run();
    return static_cast<soc_reset_reason_t>(last_run ? last_run->rom_reason : RESET_REASON_CHIP_POWER_ON);
}

esp_err_t esp_core_dump_image_check() {
    const auto& last_run = ot3::sim::Board::current().last_run();
    return last_run && !last_run->report_is_damaged ? ESP_OK : ESP_ERR_INVALID_CRC;
}

esp_err_t esp_core_dump_get_panic_reason(char* reason_buffer, std::size_t buffer_size) {
    const auto& last_run = ot3::sim::Board::current().last_run();
    if (!last_run || last_run->last_words.empty()) {
        return ESP_ERR_NOT_FOUND;
    }
    reason_buffer[last_run->last_words.copy(reason_buffer, buffer_size - 1)] = '\0';
    return ESP_OK;
}

esp_err_t esp_core_dump_get_summary(esp_core_dump_summary_t* summary) {
    const auto& last_run = ot3::sim::Board::current().last_run();
    if (!last_run || last_run->task.empty()) {
        return ESP_FAIL;
    }
    last_run->task.copy(summary->exc_task, sizeof(summary->exc_task));
    summary->exc_pc = 0x42012345;
    return ESP_OK;
}

esp_err_t esp_read_mac(std::uint8_t* mac, esp_mac_type_t /*type*/) {
    std::ranges::copy(std::to_array<std::uint8_t>({0x02, 0x00, 0x00, 0x00, 0x00, 0x01}), mac);
    return ESP_OK;
}

const char* esp_err_to_name(esp_err_t error) {
    if (error == ESP_ERR_NO_MEM) {
        return "ESP_ERR_NO_MEM";
    }
    if (error == ESP_ERR_TIMEOUT) {
        return "ESP_ERR_TIMEOUT";
    }
    return error == ESP_OK ? "ESP_OK" : "error";
}
