// A program whose version says how it behaves: "1.1.0" is good, "1.1.0-stop" crashes at the first moment, "-crash"
// after 20 s, "-hang" lets the main loop hang, "-silent" stops the control, "-nostm" has no answer of the STM32,
// "-nonet" no network, "-radio" crashes after 3 s in every start that is not reduced.
#include <esp_app_desc.h>
#include <esp_attr.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <nvs_flash.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <string_view>

#include "browser.h"
#include "nvs_storage.h"
#include "ot3/board/require.h"
#include "ot3/board/time.h"
#include "ot3/update_device/updater.h"
#include "own_area.h"
#include "task.h"

namespace {

using namespace ot3;

constexpr std::size_t kSlotBytes = 0x3D0000;
constexpr std::uint32_t kFaultMs = 20'000;
constexpr std::uint32_t kRadioFaultMs = 3'000;
/// Of design decision 68, much shorter than on the thermostat.
constexpr update::ReducedStart kReducedStart{.first_wait_ms = 40'000, .later_wait_ms = 80'000};

std::span<std::uint8_t> file_memory() {
    EXT_RAM_BSS_ATTR static std::array<std::uint8_t, kSlotBytes> bytes;
    return bytes;
}

[[nodiscard]] bool behaves(std::string_view conduct) {
    return std::string_view(std::data(esp_app_get_description()->version)).ends_with(conduct);
}

void start_watchdog() {
    const esp_task_wdt_config_t config{.timeout_ms = 30'000, .idle_core_mask = 0, .trigger_panic = true};
    board::require(esp_task_wdt_reconfigure(&config));
    board::require(esp_task_wdt_add(nullptr));
}

[[nodiscard]] bool has_address() {
    esp_netif_ip_info_t address{};
    esp_netif_t* const interface = esp_netif_get_default_netif();
    return interface != nullptr && esp_netif_get_ip_info(interface, &address) == ESP_OK && address.ip.addr != 0;
}

/// How much of its stack the task of the update has never used, whenever that changes. If it ends between
/// the two calls, the figure can be wrong: stopping the scheduler would stop only this core.
void watch_stack() {
    static unsigned told = 0;
    TaskHandle_t const task = xTaskGetHandle("OTA");
    const unsigned left = task == nullptr ? 0U : static_cast<unsigned>(uxTaskGetStackHighWaterMark(task));
    if (left != told) {
        told = left;
        ESP_LOGI("stack", "OTA: %u bytes never used", left);
    }
}

[[noreturn]] void run_main_loop(update::Updater& updater) {
    update::Health health{
        .control_passes = 0,
        .is_storage_working = true,
        .has_stm32_answered = false,
        .has_network = true,
        .is_connected = false,
        .is_hotspot_up = false,
        .is_web_answering = false,
        .answering = {.boiler = false, .room = false},
        .missing = {.boiler = false, .room = false},
    };
    bool was_connected = false;
    std::uint32_t restart_ms = 0;
    while (true) {
        const std::uint32_t now = board::now_ms();
        (void)esp_task_wdt_reset();
        if (now > kFaultMs && behaves("-crash")) {
            std::abort();
        }
        if (now > kRadioFaultMs && behaves("-radio") && !updater.is_reduced()) {
            std::abort();
        }
        while (now > kFaultMs && behaves("-hang")) {
        }
        if (now < kFaultMs || !behaves("-silent")) {
            ++health.control_passes;
        }
        health.has_stm32_answered = !behaves("-nostm");
        health.is_connected = has_address();
        if (health.is_connected && !was_connected) {
            was_connected = true;
            std::printf("CONNECTED\n");
        }
        updater.tell(health);
        watch_stack();
        if (restart_ms == 0 && (updater.needs_restart() || test::is_restart_wanted() || updater.is_try_due())) {
            restart_ms = now + (updater.needs_restart() ? update::Updater::kPauseBeforeRestartMs : 0);
        }
        if (restart_ms != 0 && now >= restart_ms && updater.prepare_restart()) {
            std::printf("RESTART\n");
            esp_restart();
        }
        board::wait_ms(50);
    }
}

constexpr app::TaskPlan kUpdate{.name = "OTA", .priority = 5, .core = tskNO_AFFINITY};

bool start_update_task(update::Updater& updater, std::uint32_t stack_bytes) {
    return app::start_short_task(
               kUpdate, stack_bytes,
               [](void* self) {
                   static_cast<update::Updater*>(self)->run();
                   vTaskDelete(nullptr);
               },
               &updater) == ESP_OK;
}

}  // namespace

// The emulator never ends the calibration of the PLL. The clock of the USB plug, for which it is, is not needed here.
extern "C" {
IRAM_ATTR void __wrap_rtc_clk_bbpll_add_consumer() {}     // NOLINT(bugprone-reserved-identifier): the linker's name
IRAM_ATTR void __wrap_rtc_clk_bbpll_remove_consumer() {}  // NOLINT(bugprone-reserved-identifier): as above

// board::now_ms(). The emulator's clock goes on over a restart; that of the chip begins anew (ESP-IDF resets it).
std::uint32_t __real__ZN3ot35board6now_msEv();   // NOLINT(bugprone-reserved-identifier): as above
std::uint32_t __wrap__ZN3ot35board6now_msEv() {  // NOLINT(bugprone-reserved-identifier): as above
    static const std::uint32_t start_ms = __real__ZN3ot35board6now_msEv();
    return __real__ZN3ot35board6now_msEv() - start_ms;
}
}

extern "C" void app_main() {
    std::printf("START %s reason %d\n", std::data(esp_app_get_description()->version),
                static_cast<int>(esp_reset_reason()));
    if (behaves("-stop")) {
        std::abort();
    }
    static std::array<char, 16> text_buffer;
    static app::NvsStorage storage(text_buffer);
    const bool is_open =
        nvs_flash_init() == ESP_OK && app::own_area::start() && storage.open("ot3-update", app::own_area::kPartition);
    static update::Updater updater(storage, file_memory(), start_update_task, kReducedStart);
    updater.check_start();
    std::printf("CHECKED trial %lu, storage %d\n", static_cast<unsigned long>(updater.state().trial_seconds_left),
                is_open ? 1 : 0);
    if (updater.is_reduced()) {
        std::printf("REDUCED %lu\n", static_cast<unsigned long>(updater.reduced_ms_left()));
    }
    start_watchdog();
    updater.start_watching();
    if (!behaves("-nonet")) {
        test::connect_network();
        static app::TaskMemory<6144> web_task;
        app::start_task(
            {.name = "web", .priority = 4, .core = tskNO_AFFINITY}, web_task,
            [](void* self) { test::serve(*static_cast<update::Updater*>(self)); }, &updater);
    }
    run_main_loop(updater);
}
