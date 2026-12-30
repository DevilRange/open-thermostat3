#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace ot3::link {

/// What went wrong with an exchange, for the statistics.
enum class ExchangeError : std::uint8_t { None, NotInitialised, Parity, OtherInvalid, Timeout };

/// What an answer means for the word that was sent.
enum class RepeatDecision : std::uint8_t { Keep, Start, Stop };

struct AnswerVerdict {
    ExchangeError error = ExchangeError::None;
    RepeatDecision repeat = RepeatDecision::Stop;
};

/// Judges an answer by its status byte (spec 02, 4.9 "After evaluation"). Independent of whether it was accepted.
[[nodiscard]] AnswerVerdict judge_answer(std::uint32_t word, std::uint8_t status);

/// Counters since the start.
struct ExchangeStatistics {
    std::uint64_t sent = 0;
    std::uint64_t not_initialised = 0;
    std::uint64_t parity_errors = 0;
    std::uint64_t other_invalid = 0;
    std::uint64_t timeouts = 0;
};

void count_error(ExchangeStatistics& statistics, ExchangeError error);

/// `otErrStats` of the web page: "parity% / other invalid% / timeouts% / not initialised%" of the words sent.
class StatisticsText {
public:
    explicit StatisticsText(const ExchangeStatistics& statistics);
    [[nodiscard]] std::string_view text() const { return {text_.data(), size_}; }

private:
    static constexpr std::size_t kMaxPercentageDigits = 3;
    static constexpr std::size_t kMaxSize = std::string_view("255% / 255% / 255% / 255%").size();

    void append(std::string_view part);
    void append_percentage(std::uint64_t count, std::uint64_t sent);

    std::array<char, kMaxSize> text_{};
    std::size_t size_ = 0;
};

/// Sends a word again after a failure, for up to 60 s (spec 02, 4.5 step 3).
class RepeatTimer {
public:
    void apply(RepeatDecision decision, std::uint32_t now_ms);
    void stop() { first_failure_ms_.reset(); }

    [[nodiscard]] bool must_repeat(std::uint32_t now_ms) const;
    [[nodiscard]] std::optional<std::uint32_t> first_failure_ms() const { return first_failure_ms_; }

private:
    std::optional<std::uint32_t> first_failure_ms_;
};

}  // namespace ot3::link
