// The simulated scheduler itself: if it were wrong, all traces would be.
#include "sim/kernel.h"

#include <doctest/doctest.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <string>
#include <vector>

using ot3::sim::Kernel;
using ot3::sim::Trace;

TEST_CASE("a task with a higher priority runs at once, one with a lower priority when the others wait") {
    Trace trace;
    Kernel kernel(trace);
    std::vector<std::string> order;
    kernel.start_main([&] {
        kernel.create_task("low", 0, [&] {
            order.emplace_back("low");
            kernel.end_task();
        });
        kernel.create_task("high", 5, [&] {
            order.emplace_back("high");
            kernel.sleep_ms(3);
            order.emplace_back("high again");
            kernel.end_task();
        });
        order.emplace_back("main");
        kernel.sleep_ms(2);
        order.emplace_back("main again");
        kernel.end_task();
    });
    kernel.run_until(10);
    CHECK(order == std::vector<std::string>{"high", "main", "low", "main again", "high again"});
    CHECK(kernel.now_ms() == 10.0);
}

TEST_CASE("a mutex is waited for until its time limit") {
    Trace trace;
    Kernel kernel(trace);
    StaticSemaphore_t memory{};
    double given_up_at = 0.0;
    double got_it_at = 0.0;
    kernel.start_main([&] {
        const SemaphoreHandle_t mutex = xSemaphoreCreateMutexStatic(&memory);
        kernel.create_task("second", 2, [&, mutex] {
            kernel.sleep_ms(1);
            CHECK(xSemaphoreTake(mutex, 5) == pdFALSE);
            given_up_at = kernel.now_ms();
            CHECK(xSemaphoreTake(mutex, portMAX_DELAY) == pdTRUE);
            got_it_at = kernel.now_ms();
            kernel.end_task();
        });
        CHECK(xSemaphoreTake(mutex, 0) == pdTRUE);
        kernel.sleep_ms(20);
        xSemaphoreGive(mutex);
        kernel.end_task();
    });
    kernel.run_until(50);
    CHECK(given_up_at == 6.0);
    CHECK(got_it_at == 20.0);
}

TEST_CASE("a task has a mutex until it gives it back, and a signal belongs to nobody") {
    Trace trace;
    Kernel kernel(trace);
    StaticSemaphore_t mutex_memory{};
    StaticSemaphore_t signal_memory{};
    std::vector<bool> has_mutex;
    kernel.start_main([&] {
        const SemaphoreHandle_t mutex = xSemaphoreCreateMutexStatic(&mutex_memory);
        const SemaphoreHandle_t signal = xSemaphoreCreateBinaryStatic(&signal_memory);
        const auto look = [&] { has_mutex.push_back(kernel.has_mutex()); };
        look();
        xSemaphoreTake(mutex, 0);
        look();
        xSemaphoreGive(signal);
        look();
        xSemaphoreGive(mutex);
        xSemaphoreTake(signal, 0);
        look();
        kernel.end_task();
    });
    kernel.run_until(1);
    CHECK(has_mutex == std::vector<bool>{false, true, true, false});
}

TEST_CASE("a queue keeps the order and refuses what does not fit") {
    Trace trace;
    Kernel kernel(trace);
    StaticQueue_t control{};
    std::array<std::uint8_t, 2 * sizeof(int)> memory{};
    std::vector<int> received;
    int refused = 0;
    kernel.start_main([&] {
        const QueueHandle_t queue = xQueueCreateStatic(2, sizeof(int), memory.data(), &control);
        for (int round = 0; round < 3; ++round) {
            for (const int value : {1, 2, 3}) {
                refused += xQueueSend(queue, &value, 0) == pdTRUE ? 0 : 1;
            }
            int value = 0;
            while (xQueueReceive(queue, &value, 0) == pdTRUE) {
                received.push_back(value);
            }
        }
        kernel.end_task();
    });
    kernel.run_until(1);
    CHECK(received == std::vector<int>{1, 2, 1, 2, 1, 2});
    CHECK(refused == 3);
}

TEST_CASE("something from outside happens between the tasks") {
    Trace trace;
    Kernel kernel(trace);
    double noticed_at = 0.0;
    bool pressed = false;
    kernel.at(7.5, [&] { pressed = true; });
    kernel.start_main([&] {
        kernel.wait_for([&] { return pressed; }, std::nullopt);
        noticed_at = kernel.now_ms();
        kernel.end_task();
    });
    kernel.run_until(20);
    CHECK(noticed_at == 7.5);
}
