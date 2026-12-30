#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "ot3/weather_answer.h"
#include "ot3/weather_request.h"

namespace ot3::weather {

/// One request on its way: collects the answer within the limits for size and time. The main loop begins it and takes
/// its outcome; in between it belongs to the task that asks. Too large for a stack.
class Transfer {
public:
    /// Full answers with the longest names that we could make up have 930 bytes (OpenWeatherMap) and 1,113 bytes
    /// (WeatherAPI; 1,380 with everything that costs money). Three times as much, because the services add fields.
    static constexpr std::size_t kLargestAnswer = 4096;
    /// For the whole request, so that a service that sends a byte now and then does not keep the task for ever.
    static constexpr std::uint32_t kLongestMs = 20'000;
    /// For each single call of the driver, as the original: connecting, waiting for the next bytes.
    static constexpr int kLongestCallMs = 10'000;

    void begin(std::uint32_t now_ms, const Request& wanted);
    [[nodiscard]] const Request& request() const { return request_; }

    /// Takes the next bytes of the answer, any number of them. False: stop reading and close the connection.
    [[nodiscard]] bool take(std::uint32_t now_ms, std::span<const char> piece);
    /// The end, in every case. `status`: of the HTTP answer; nothing if none came or if the connection broke.
    void finish(std::uint32_t now_ms, std::optional<int> status);

    /// Only after finish().
    [[nodiscard]] const Outcome& outcome() const { return outcome_; }

private:
    Request request_;
    Outcome outcome_;
    std::array<char, kLargestAnswer> body_{};
    std::size_t size_ = 0;
    std::uint32_t began_ms_ = 0;
    std::optional<Failure> stopped_by_;
};

}  // namespace ot3::weather
