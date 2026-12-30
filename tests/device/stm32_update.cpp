#include <driver/gpio.h>
#include <esp_err.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <array>

#include "ot3/board/stm_updater.h"
#include "ot3/board/time.h"
#include "scenarios.h"

namespace ot3::device_test {
namespace {

[[noreturn]] void install(void* link) {
    constexpr std::uint32_t kUploadedAfterMs = 11'000;
    board::wait_ms(kUploadedAfterMs);
    static_cast<void>(board::StmUpdater(*static_cast<board::StmLink*>(link)).install(stm32_program()));
    vTaskDelete(nullptr);
    while (true) {
        board::wait_ms(1);
    }
}

}  // namespace

std::vector<std::uint8_t> stm32_program() {
    constexpr std::size_t kBytes = 1'000;
    std::vector<std::uint8_t> program(kBytes);
    for (std::size_t place = 0; place < kBytes; ++place) {
        program[place] = static_cast<std::uint8_t>(3U + (7U * (place % 256U)));
    }
    return program;
}

void update_stm32() {
    static board::StmLink link({});
    static std::array<StackType_t, 6'144> stack;
    static StaticTask_t task;
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    link.start();
    xTaskCreateStaticPinnedToCore(install, "httpd", stack.size(), &link, 5, stack.data(), &task, tskNO_AFFINITY);
    vTaskDelete(nullptr);
}

}  // namespace ot3::device_test
