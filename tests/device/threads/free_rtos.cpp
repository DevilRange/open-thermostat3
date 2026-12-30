#include "threads/free_rtos.h"

#include <driver/gpio.h>
#include <driver/uart.h>
#include <esp_err.h>
#include <esp_log.h>
#include <esp_pm.h>
#include <esp_sleep.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <numeric>
#include <span>
#include <thread>
#include <vector>

struct esp_pm_lock {
    std::atomic<int> held = 0;
};

namespace {

using Clock = std::chrono::steady_clock;
using std::chrono::microseconds;

constexpr std::int64_t kTickUs = 1000 / ot3::threads::kSpeed;

/// Ends a task from inside.
struct Stop {};

/// What semaphores and queues are made of: `count` things that can be taken.
struct Counter {
    std::mutex mutex;
    std::condition_variable changed;
    std::size_t count = 0;
    std::size_t most = 1;
};

struct World {
    const Clock::time_point start = Clock::now();
    std::atomic<bool> stopping = false;
    std::atomic<bool> held_twice = false;
    std::mutex mutex;  // for everything below
    std::vector<std::thread> tasks;
    std::deque<Counter> counters;
    std::deque<esp_pm_lock> awake_locks;
    std::deque<std::uint8_t> received;
    std::uint32_t questions = 0;
    gpio_isr_t handler = nullptr;
    void* handler_argument = nullptr;
};

World& world() {
    static World instance;
    return instance;
}

Counter& new_counter(std::size_t count, std::size_t most) {
    const std::scoped_lock lock(world().mutex);
    Counter& counter = world().counters.emplace_back();
    counter.count = count;
    counter.most = most;
    return counter;
}

Counter& counter_of(void* real) {
    return *static_cast<Counter*>(real);
}

/// Waits in short steps, so that stop_all() ends a wait without a limit too.
bool wait_for_one(Counter& counter, std::unique_lock<std::mutex>& lock, TickType_t wait) {
    const Clock::time_point end = Clock::now() + microseconds(std::int64_t{wait} * kTickUs);
    while (counter.count == 0) {
        if (world().stopping) {
            throw Stop{};
        }
        if (wait != portMAX_DELAY && Clock::now() >= end) {
            return false;
        }
        counter.changed.wait_for(lock, microseconds(kTickUs * 5));
    }
    return true;
}

}  // namespace

namespace ot3::threads {

void stop_all() {
    world().stopping = true;
    std::vector<std::thread> tasks;
    {
        const std::scoped_lock lock(world().mutex);
        tasks.swap(world().tasks);
    }
    for (std::thread& task : tasks) {
        task.join();
    }
    const std::scoped_lock lock(world().mutex);
    world().counters.clear();
    world().received.clear();
    world().questions = 0;
    world().handler = nullptr;
    world().awake_locks.clear();
    world().held_twice = false;
    world().stopping = false;
}

int awake_locks_held() {
    const std::scoped_lock lock(world().mutex);
    return std::accumulate(world().awake_locks.begin(), world().awake_locks.end(), 0,
                           [](int sum, const esp_pm_lock& one) { return sum + one.held; });
}

bool an_awake_lock_was_held_twice() {
    return world().held_twice;
}

std::uint32_t questions_to_stm32() {
    const std::scoped_lock lock(world().mutex);
    return world().questions;
}

void stm32_sends(const void* bytes, std::uint32_t size) {
    gpio_isr_t handler = nullptr;
    void* argument = nullptr;
    {
        const std::scoped_lock lock(world().mutex);
        handler = world().handler;
        argument = world().handler_argument;
    }
    for (const std::uint8_t byte : std::span(static_cast<const std::uint8_t*>(bytes), size)) {
        if (handler != nullptr) {
            handler(argument);
        }
        const std::scoped_lock lock(world().mutex);
        world().received.push_back(byte);
    }
}

}  // namespace ot3::threads

std::int64_t esp_timer_get_time() {
    return std::chrono::duration_cast<microseconds>(Clock::now() - world().start).count() * ot3::threads::kSpeed;
}

TaskHandle_t xTaskCreateStaticPinnedToCore(TaskFunction_t body, const char* /*name*/, std::uint32_t /*stack_bytes*/,
                                           void* argument, UBaseType_t /*priority*/, StackType_t* /*stack*/,
                                           StaticTask_t* task, BaseType_t /*core*/) {
    const std::scoped_lock lock(world().mutex);
    world().tasks.emplace_back([body, argument] {
        try {
            body(argument);
        } catch (const Stop&) {  // the end of this task
        }
    });
    return task;
}

void vTaskDelete(TaskHandle_t /*task*/) {
    throw Stop{};
}

void vTaskDelay(TickType_t ticks) {
    if (world().stopping) {
        throw Stop{};
    }
    std::this_thread::sleep_for(microseconds(std::int64_t{ticks} * kTickUs));
}

TaskHandle_t xTaskGetCurrentTaskHandle() {
    thread_local char mark = 0;  // its address is another one in each thread
    return &mark;
}

SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t* memory) {
    memory->real = &new_counter(1, 1);
    return memory;
}

SemaphoreHandle_t xSemaphoreCreateBinaryStatic(StaticSemaphore_t* memory) {
    memory->real = &new_counter(0, 1);
    return memory;
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t semaphore, TickType_t wait) {
    Counter& counter = counter_of(semaphore->real);
    std::unique_lock lock(counter.mutex);
    if (!wait_for_one(counter, lock, wait)) {
        return pdFALSE;
    }
    --counter.count;
    return pdTRUE;
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t semaphore) {
    Counter& counter = counter_of(semaphore->real);
    const std::scoped_lock lock(counter.mutex);
    if (counter.count == counter.most) {
        return pdFALSE;
    }
    ++counter.count;
    counter.changed.notify_one();
    return pdTRUE;
}

QueueHandle_t xQueueCreateStatic(UBaseType_t length, UBaseType_t item_size, std::uint8_t* memory,
                                 StaticQueue_t* queue) {
    *queue = {.memory = memory,
              .length = length,
              .item_size = item_size,
              .first = 0,
              .count = 0,
              .real = &new_counter(0, length)};
    return queue;
}

/// Without waiting for room, which nobody asks for.
BaseType_t xQueueSend(QueueHandle_t queue, const void* item, TickType_t /*wait*/) {
    Counter& counter = counter_of(queue->real);
    const std::scoped_lock lock(counter.mutex);
    if (counter.count == counter.most) {
        return pdFALSE;
    }
    const std::size_t place = (queue->first + counter.count) % queue->length;
    std::memcpy(queue->memory + (place * queue->item_size), item, queue->item_size);
    ++counter.count;
    counter.changed.notify_one();
    return pdTRUE;
}

BaseType_t xQueueReceive(QueueHandle_t queue, void* item, TickType_t wait) {
    Counter& counter = counter_of(queue->real);
    std::unique_lock lock(counter.mutex);
    if (!wait_for_one(counter, lock, wait)) {
        return pdFALSE;
    }
    std::memcpy(item, queue->memory + (queue->first * queue->item_size), queue->item_size);
    queue->first = (queue->first + 1) % queue->length;
    --counter.count;
    return pdTRUE;
}

esp_err_t esp_pm_lock_create(esp_pm_lock_type_t /*type*/, int /*argument*/, const char* /*name*/,
                             esp_pm_lock_handle_t* handle) {
    const std::scoped_lock lock(world().mutex);
    *handle = &world().awake_locks.emplace_back();
    return ESP_OK;
}
esp_err_t esp_pm_lock_acquire(esp_pm_lock_handle_t handle) {
    std::this_thread::yield();  // an interrupt can be held up on its way here by another one
    if (++handle->held > 1) {
        world().held_twice = true;
    }
    return ESP_OK;
}
esp_err_t esp_pm_lock_release(esp_pm_lock_handle_t handle) {
    int held = handle->held;
    while (held > 0 && !handle->held.compare_exchange_weak(held, held - 1)) {
    }
    return held > 0 ? ESP_OK : ESP_ERR_INVALID_STATE;  // nobody holds it: as in the real one, it stays at 0
}

int uart_write_bytes(uart_port_t /*uart*/, const void* /*bytes*/, std::size_t size) {
    const std::scoped_lock lock(world().mutex);
    ++world().questions;
    return static_cast<int>(size);
}
esp_err_t uart_get_buffered_data_len(uart_port_t /*uart*/, std::size_t* size) {
    const std::scoped_lock lock(world().mutex);
    *size = world().received.size();
    return ESP_OK;
}
int uart_read_bytes(uart_port_t /*uart*/, void* buffer, std::uint32_t size, TickType_t /*wait*/) {
    const std::scoped_lock lock(world().mutex);
    auto& received = world().received;
    const auto count = static_cast<std::ptrdiff_t>(std::min<std::size_t>(size, received.size()));
    std::copy_n(received.begin(), count, static_cast<std::uint8_t*>(buffer));
    received.erase(received.begin(), received.begin() + count);
    return static_cast<int>(count);
}
esp_err_t gpio_isr_handler_add(gpio_num_t /*pin*/, gpio_isr_t handler, void* argument) {
    const std::scoped_lock lock(world().mutex);
    world().handler = handler;
    world().handler_argument = argument;
    return ESP_OK;
}

// Set-up of pins and UART: nothing to do here.
const char* esp_err_to_name(esp_err_t /*result*/) {
    return "error";
}
esp_err_t uart_param_config(uart_port_t /*uart*/, const uart_config_t* /*config*/) {
    return ESP_OK;
}
esp_err_t uart_set_pin(uart_port_t /*uart*/, int /*tx*/, int /*rx*/, int /*rts*/, int /*cts*/) {
    return ESP_OK;
}
esp_err_t uart_driver_install(uart_port_t /*uart*/, int /*rx_buffer*/, int /*tx_buffer*/, int /*queue_size*/,
                              QueueHandle_t* /*queue*/, int /*intr_flags*/) {
    return ESP_OK;
}
esp_err_t uart_set_wakeup_threshold(uart_port_t /*uart*/, int /*edges*/) {
    return ESP_OK;
}
esp_err_t uart_wait_tx_done(uart_port_t /*uart*/, TickType_t /*wait*/) {
    return ESP_OK;
}
esp_err_t gpio_config(const gpio_config_t* /*config*/) {
    return ESP_OK;
}
esp_err_t gpio_set_level(gpio_num_t /*pin*/, std::uint32_t /*level*/) {
    return ESP_OK;
}
esp_err_t gpio_set_direction(gpio_num_t /*pin*/, gpio_mode_t /*mode*/) {
    return ESP_OK;
}
esp_err_t gpio_set_pull_mode(gpio_num_t /*pin*/, gpio_pull_mode_t /*pull*/) {
    return ESP_OK;
}
esp_err_t gpio_set_intr_type(gpio_num_t /*pin*/, gpio_int_type_t /*type*/) {
    return ESP_OK;
}
esp_err_t gpio_intr_enable(gpio_num_t /*pin*/) {
    return ESP_OK;
}
esp_err_t gpio_wakeup_enable(gpio_num_t /*pin*/, gpio_int_type_t /*type*/) {
    return ESP_OK;
}
esp_err_t gpio_sleep_sel_dis(gpio_num_t /*pin*/) {
    return ESP_OK;
}
esp_err_t esp_sleep_enable_uart_wakeup(int /*uart*/) {
    return ESP_OK;
}
esp_err_t esp_sleep_enable_gpio_wakeup() {
    return ESP_OK;
}

/// Nobody counts log lines here.
vprintf_like_t esp_log_set_vprintf(vprintf_like_t function) {
    return function;
}
