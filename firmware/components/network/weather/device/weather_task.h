#pragma once

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <optional>

#include "ot3/weather_transfer.h"
#include "weather_part.h"

namespace ot3::network {

inline constexpr std::size_t kWeatherStackBytes = 6144;  // the original has 4096, in internal memory
using WeatherStack = std::array<StackType_t, kWeatherStackBytes>;

/// Sends the requests in a task of its own, which begins with the first one and then waits for the next. Its stack is
/// in PSRAM, so it takes nothing of the internal memory. That is allowed because this task never writes to the flash.
class WeatherTask final : public WeatherSender {
public:
    void send(weather::Transfer& transfer) override;
    /// Acts within a quarter of a second, or, while the connection is being made, when that ends.
    void cancel() override { is_cancelled_ = true; }
    [[nodiscard]] bool has_ended() const override { return has_ended_.load(); }

private:
    void start();
    [[noreturn]] void run();
    /// The status of the answer; nothing if none came or if it broke off.
    [[nodiscard]] std::optional<int> ask() const;

    StaticTask_t task_memory_{};
    StaticSemaphore_t wish_memory_{};
    SemaphoreHandle_t wish_ = nullptr;  // for the next request; there is none before the first one
    weather::Transfer* transfer_ = nullptr;
    std::atomic<bool> is_cancelled_ = false;
    std::atomic<bool> has_ended_ = true;
};

}  // namespace ot3::network

namespace ot3::reserved {

/// In PSRAM.
[[nodiscard]] network::WeatherStack& weather_stack();

}  // namespace ot3::reserved
