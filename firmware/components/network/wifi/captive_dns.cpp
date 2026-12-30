#include "captive_dns.h"

#include <algorithm>
#include <array>
#include <optional>

namespace ot3::network {

namespace {

constexpr std::size_t kHeader = 12;
constexpr std::size_t kFlags = 2;          // place of the flags in the header
constexpr std::size_t kQuestionCount = 4;  // place of the number of questions
constexpr std::size_t kLongestLabel = 63;
constexpr std::size_t kTypeAndClass = 4;
constexpr unsigned kResponse = 0x80;  // first byte of the flags
constexpr unsigned kOperation = 0x78;
constexpr unsigned kRecursionWanted = 0x01;
constexpr std::uint8_t kRecursionAvailable = 0x80;  // second byte
constexpr std::uint8_t kTypeA = 1;
constexpr std::uint8_t kTypeAny = 255;

/// Where the name that begins at `place` has ended. Nothing: it is broken, or compressed, which no question needs.
std::optional<std::size_t> end_of_name(std::span<const std::uint8_t> message, std::size_t place) {
    while (place < message.size()) {
        const std::size_t length = message[place];
        if (length == 0) {
            return place + 1;
        }
        if (length > kLongestLabel) {
            return std::nullopt;
        }
        place += length + 1;
    }
    return std::nullopt;
}

/// The one question of a message with its type and class.
std::optional<std::span<const std::uint8_t>> question_in(std::span<const std::uint8_t> message) {
    if (message.size() < kHeader || (message[kFlags] & (kResponse | kOperation)) != 0 || message[kQuestionCount] != 0 ||
        message[kQuestionCount + 1] != 1) {
        return std::nullopt;
    }
    const std::optional<std::size_t> end = end_of_name(message, kHeader);
    if (!end.has_value() || message.size() - *end < kTypeAndClass) {
        return std::nullopt;
    }
    return message.subspan(kHeader, *end + kTypeAndClass - kHeader);
}

}  // namespace

std::size_t answer_dns(std::span<const std::uint8_t> question, const Ipv4& address, std::span<std::uint8_t> answer) {
    const auto asked = question_in(question);
    if (!asked.has_value()) {
        return 0;
    }
    const std::span<const std::uint8_t> type = asked->last(kTypeAndClass);
    const bool has_address = type[0] == 0 && (type[1] == kTypeA || type[1] == kTypeAny);
    const std::array<std::uint8_t, kHeader> header = {
        question[0],
        question[1],
        static_cast<std::uint8_t>(kResponse | (question[kFlags] & kRecursionWanted)),
        kRecursionAvailable,
        0,
        1,  // one question
        0,
        static_cast<std::uint8_t>(has_address ? 1 : 0),
    };
    // Name: that of the question. Type A, class IN, valid for 10 s, so that no phone keeps it, 4 bytes.
    constexpr std::array<std::uint8_t, 12> kRecord = {0xC0, kHeader, 0, kTypeA, 0, 1, 0, 0, 0, 10, 0, 4};

    const std::size_t length = kHeader + asked->size() + (has_address ? kRecord.size() + address.size() : 0);
    if (length > answer.size()) {
        return 0;
    }
    auto place = std::ranges::copy(header, answer.begin()).out;
    place = std::ranges::copy(*asked, place).out;
    if (has_address) {
        place = std::ranges::copy(kRecord, place).out;
        std::ranges::copy(address, place);
    }
    return length;
}

}  // namespace ot3::network
