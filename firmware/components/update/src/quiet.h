#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <cstdint>

#include "ot3/board/time.h"
#include "ot3/elapsed.h"
#include "ot3/update_device/updater.h"

namespace ot3::update {

/// As long as it lives, the main loop does not write to the flash.
class Updater::Quiet {
public:
    explicit Quiet(QuietFlash& flash) : flash_(flash) {
        constexpr std::uint32_t kLongestWaitMs = 5000;  // a version may be left just because its main loop hangs
        const std::uint32_t begun_ms = board::now_ms();
        flash_.ask();
        while (!flash_.is_quiet() && !has_elapsed(board::now_ms(), begun_ms, kLongestWaitMs)) {
            vTaskDelay(1);
        }
    }
    ~Quiet() { flash_.release(); }
    Quiet(const Quiet&) = delete;
    Quiet& operator=(const Quiet&) = delete;
    Quiet(Quiet&&) = delete;
    Quiet& operator=(Quiet&&) = delete;

private:
    QuietFlash& flash_;
};

}  // namespace ot3::update
