#include "ot3/ot_errors.h"

#include <charconv>
#include <span>

#include "ot3/elapsed.h"
#include "ot3/ot_frame.h"
#include "ot3/stm_messages.h"

namespace ot3::link {

namespace {

constexpr std::uint32_t kRepeatForMs = 60'000;
constexpr std::uint64_t kPercent = 100;

AnswerVerdict judge_invalid(std::uint32_t word) {
    if (!has_good_parity(word)) {
        return {.error = ExchangeError::Parity, .repeat = RepeatDecision::Start};
    }
    switch (parse_word(word).type) {
        case MessageType::UnknownDataId:
            return {.error = ExchangeError::None, .repeat = RepeatDecision::Stop};
        case MessageType::DataInvalid:
            return {.error = ExchangeError::OtherInvalid, .repeat = RepeatDecision::Stop};
        default:
            return {.error = ExchangeError::OtherInvalid, .repeat = RepeatDecision::Start};
    }
}

}  // namespace

AnswerVerdict judge_answer(std::uint32_t word, std::uint8_t status) {
    switch (status) {
        case answer_status::kNotInitialised:
            return {.error = ExchangeError::NotInitialised, .repeat = RepeatDecision::Keep};
        case answer_status::kInvalid:
            return judge_invalid(word);
        case answer_status::kTimeout:
            return {.error = ExchangeError::Timeout, .repeat = RepeatDecision::Start};
        default:
            return {.error = ExchangeError::None, .repeat = RepeatDecision::Stop};
    }
}

void count_error(ExchangeStatistics& statistics, ExchangeError error) {
    switch (error) {
        case ExchangeError::None:
            break;
        case ExchangeError::NotInitialised:
            ++statistics.not_initialised;
            break;
        case ExchangeError::Parity:
            ++statistics.parity_errors;
            break;
        case ExchangeError::OtherInvalid:
            ++statistics.other_invalid;
            break;
        case ExchangeError::Timeout:
            ++statistics.timeouts;
            break;
    }
}

StatisticsText::StatisticsText(const ExchangeStatistics& statistics) {
    append_percentage(statistics.parity_errors, statistics.sent);
    append(" / ");
    append_percentage(statistics.other_invalid, statistics.sent);
    append(" / ");
    append_percentage(statistics.timeouts, statistics.sent);
    append(" / ");
    append_percentage(statistics.not_initialised, statistics.sent);
}

void StatisticsText::append(std::string_view part) {
    const std::span<char> buffer(text_);
    for (const char character : part) {
        buffer[size_] = character;
        ++size_;
    }
}

void StatisticsText::append_percentage(std::uint64_t count, std::uint64_t sent) {
    // Only 8 bits of the percentage are kept, as in the original (spec 02, 9.3 no. 7).
    const auto percentage = sent == 0 ? std::uint8_t{0} : static_cast<std::uint8_t>(count * kPercent / sent);
    std::array<char, kMaxPercentageDigits> digits{};
    const char* const end = std::to_chars(digits.begin(), digits.end(), percentage).ptr;
    append({digits.begin(), end});
    append("%");
}

void RepeatTimer::apply(RepeatDecision decision, std::uint32_t now_ms) {
    if (decision == RepeatDecision::Stop) {
        stop();
    } else if (decision == RepeatDecision::Start && !first_failure_ms_.has_value()) {
        first_failure_ms_ = now_ms;
    }
}

bool RepeatTimer::must_repeat(std::uint32_t now_ms) const {
    return first_failure_ms_.has_value() && elapsed_ms(now_ms, *first_failure_ms_) <= kRepeatForMs;
}

}  // namespace ot3::link
