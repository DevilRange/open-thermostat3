#include "ot3/sensors_ble_statistics.h"

#include <charconv>
#include <limits>
#include <span>

#include "ot3/elapsed.h"

namespace ot3::sensors {

void ReceptionStatistics::value_arrived(std::uint32_t now_ms, std::uint8_t counter) {
    const auto difference = static_cast<std::uint8_t>(counter - last_counter_);
    count(counter, difference);
    average(difference, elapsed_ms(now_ms, last_value_ms_));
    last_counter_ = counter;
    last_value_ms_ = now_ms;
    has_last_time_ = true;
    has_value_ = true;
    is_first_ = false;
}

void ReceptionStatistics::read_failed(std::uint8_t counter) {
    ++lost_;
    last_counter_ = counter;
    is_first_ = false;
}

void ReceptionStatistics::clear_counts() {
    received_ = 0;
    lost_ = 0;
    is_first_ = true;
}

void ReceptionStatistics::count(std::uint8_t counter, std::uint8_t difference) {
    constexpr std::uint8_t kNotCounted = 255;  // only from 0 to 255
    if (is_first_) {
        received_ += counter != last_counter_ ? 1 : 0;
        return;
    }
    // A lower counter is a wrap or a restart of the thermometer, the same one a repeated packet.
    if (counter > last_counter_ && difference != kNotCounted) {
        ++received_;
        lost_ += difference - 1U;
    }
}

void ReceptionStatistics::average(std::uint8_t difference, std::uint32_t since_last_ms) {
    constexpr std::uint8_t kLargestDifference = 32;
    constexpr std::uint32_t kWeightOfAverage = 3;
    constexpr std::uint32_t kSumOfWeights = 4;
    // As in the original, the time 0 stands for "no value yet", also if one came then.
    if (last_value_ms_ == 0 || since_last_ms == 0 || difference == 0 || difference > kLargestDifference) {
        return;
    }
    average_interval_ms_ = ((kWeightOfAverage * average_interval_ms_) + (since_last_ms / difference)) / kSumOfWeights;
}

std::uint32_t ReceptionStatistics::loss_percent() const {
    constexpr std::uint32_t kPercent = 100;
    return has_loss() ? lost_ * kPercent / (lost_ + received_) : 0;
}

LossText::LossText(const ReceptionStatistics& statistics) {
    if (!statistics.has_loss()) {
        append("--");
        return;
    }
    append(statistics.loss_percent());
    append("% (");
    append(statistics.received());
    append(" / ");
    append(statistics.lost());
    append(")");
}

void LossText::append(std::string_view addition) {
    const std::span<char> places(characters_);
    for (const char character : addition) {
        places[size_] = character;
        ++size_;
    }
}

void LossText::append(std::uint32_t number) {
    std::array<char, std::numeric_limits<std::uint32_t>::digits10 + 1> digits{};
    const char* const end = std::to_chars(digits.begin(), digits.end(), number).ptr;
    append(std::string_view(digits.data(), static_cast<std::size_t>(end - digits.data())));
}

}  // namespace ot3::sensors
