#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace ot3::sensors {

/// When the values of the thermometer arrive, and how many get lost (spec 05b, 7.4). Every value has a counter of 8
/// bits: the one in the packet, or the number of the read over a connection. All arithmetic in 32 bits, as in the
/// original.
class ReceptionStatistics {
public:
    void value_arrived(std::uint32_t now_ms, std::uint8_t counter);
    /// A read over a connection gave no value.
    void read_failed(std::uint8_t counter);

    /// The source was chosen again: it has no value yet. Counting goes on as if there had been no pause.
    void start_again() { has_value_ = false; }
    /// The address was changed or emptied: the next value leaves the average alone.
    void forget_last_time() {
        last_value_ms_ = 0;
        has_last_time_ = false;
    }
    /// The next counter does not go on from the last one: nothing was lost in between.
    void start_new_count() {
        is_first_ = true;
        forget_last_time();
    }
    /// Another thermometer was chosen. Average and last counter stay, as in the original (spec 05b, 7.1).
    void clear_counts();

    /// A value has arrived since the last start_again().
    [[nodiscard]] bool has_value() const { return has_value_; }
    /// The time of the last value is known, also from before the last start_again(). A value can come at the time 0.
    [[nodiscard]] bool has_last_time() const { return has_last_time_; }
    /// Arrival of that value; 0 if there is none.
    [[nodiscard]] std::uint32_t last_value_ms() const { return last_value_ms_; }
    [[nodiscard]] std::uint32_t received() const { return received_; }
    [[nodiscard]] std::uint32_t lost() const { return lost_; }
    [[nodiscard]] std::uint32_t average_interval_ms() const { return average_interval_ms_; }

    /// The loss is known: there is a value, and something was counted.
    [[nodiscard]] bool has_loss() const { return has_value_ && (received_ != 0 || lost_ != 0); }
    /// Whole percent; 0 as long as it is not known.
    [[nodiscard]] std::uint32_t loss_percent() const;

private:
    void count(std::uint8_t counter, std::uint8_t difference);
    void average(std::uint8_t difference, std::uint32_t since_last_ms);

    static constexpr std::uint32_t kStartIntervalMs = 60'000;

    std::uint32_t received_ = 0;
    std::uint32_t lost_ = 0;
    std::uint32_t average_interval_ms_ = kStartIntervalMs;
    std::uint32_t last_value_ms_ = 0;
    std::uint8_t last_counter_ = 0;
    bool has_value_ = false;
    bool has_last_time_ = false;
    bool is_first_ = true;  // no value or failed read of this thermometer yet: nothing was lost before the next value
};

/// The loss for page and screen: "33% (2 / 1)" with the values received and lost, or "--" as long as it is not known.
class LossText {
public:
    explicit LossText(const ReceptionStatistics& statistics);
    [[nodiscard]] std::string_view text() const { return {characters_.data(), size_}; }

private:
    void append(std::string_view addition);
    void append(std::uint32_t number);

    // Room for the longest text: "100% (", 10 digits, " / ", 10 digits, ")".
    static constexpr std::size_t kLongest = 30;

    std::array<char, kLongest> characters_{};
    std::size_t size_ = 0;
};

}  // namespace ot3::sensors
