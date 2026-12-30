#include <doctest/doctest.h>

#include <array>
#include <cstddef>
#include <optional>
#include <random>
#include <string>

#include "message_parts.h"

namespace {

using namespace ot3::network;
using ot3::mqtt::Received;

constexpr Retained kFresh(false);
constexpr Retained kKept(true);

struct Bench {
    std::array<char, 10> memory{};
    MessageParts parts{memory};
};

TEST_CASE("a message in one piece comes out as it is, also an empty one") {
    Bench bench;
    const std::optional<Received> message =
        bench.parts.add({.topic = "a/b", .payload = "0123456789", .total = 10, .retained = kKept});
    REQUIRE(message.has_value());
    CHECK(message->topic == "a/b");
    CHECK(message->payload == "0123456789");
    CHECK(message->retained);
    const std::optional<Received> empty = bench.parts.add({.topic = "c", .payload = {}, .retained = kFresh});
    REQUIRE(empty.has_value());
    CHECK(empty->topic == "c");
    CHECK(empty->payload.empty());
    CHECK_FALSE(empty->retained);
}

TEST_CASE("the pieces of a long message are put together; only the first one has the topic") {
    Bench bench;
    CHECK_FALSE(bench.parts.add({.topic = "a", .payload = "0123", .total = 9, .retained = kKept}).has_value());
    CHECK_FALSE(
        bench.parts.add({.topic = {}, .payload = "4567", .offset = 4, .total = 9, .retained = kFresh}).has_value());
    const std::optional<Received> message =
        bench.parts.add({.topic = {}, .payload = "8", .offset = 8, .total = 9, .retained = kKept});
    REQUIRE(message.has_value());
    CHECK(message->topic == "a");
    CHECK(message->payload == "012345678");
    CHECK(message->retained);
    CHECK_FALSE(bench.parts.add({.topic = {}, .payload = {}, .offset = 9, .total = 9, .retained = kFresh})
                    .has_value());  // once only
    CHECK_FALSE(
        bench.parts.add({.topic = {}, .payload = "x", .offset = 9, .total = 9, .retained = kFresh}).has_value());
}

TEST_CASE("a message that is longer than the memory is left out with all its pieces") {
    Bench bench;
    CHECK_FALSE(bench.parts.add({.topic = "a", .payload = "01234", .total = 11, .retained = kFresh}).has_value());
    CHECK(bench.parts.is_too_long());
    CHECK_FALSE(
        bench.parts.add({.topic = {}, .payload = "56789a", .offset = 5, .total = 11, .retained = kFresh}).has_value());
    CHECK_FALSE(bench.parts.is_too_long());  // told once
    CHECK(bench.parts.add({.topic = "a", .payload = "b", .total = 1, .retained = kFresh}).has_value());
}

TEST_CASE("a message with a longer topic than ours is left out") {
    Bench bench;
    const std::string longest(ot3::mqtt::Topic::kLongest, 't');
    CHECK(bench.parts.add({.topic = longest, .payload = "b", .total = 1, .retained = kFresh}).has_value());
    CHECK_FALSE(bench.parts.add({.topic = longest + "t", .payload = "b", .total = 1, .retained = kFresh}).has_value());
    CHECK(bench.parts.is_too_long());  // for a line in the log
}

TEST_CASE("nothing comes out if a piece is missing, comes twice or is too large") {
    Bench bench;
    const auto begin = [&] {
        return bench.parts.add({.topic = "a", .payload = "0123", .total = 9, .retained = kFresh}).has_value();
    };
    for (const MessagePart& wrong : {
             MessagePart{.topic = {}, .payload = "78", .offset = 7, .total = 9, .retained = kFresh},
             MessagePart{.topic = {}, .payload = "3456", .offset = 3, .total = 9, .retained = kFresh},
             MessagePart{.topic = {}, .payload = "34567", .offset = 3, .total = 9, .retained = kFresh},
             MessagePart{.topic = {}, .payload = "456789", .offset = 4, .total = 9, .retained = kFresh},
         }) {
        CHECK_FALSE(begin());
        CHECK_FALSE(bench.parts.add(wrong).has_value());
        CHECK_FALSE(bench.parts.add({.topic = {}, .payload = "45678", .offset = 4, .total = 9, .retained = kFresh})
                        .has_value());
    }
    CHECK_FALSE(begin());  // cut off by a broken connection; the next message begins anew
    const std::optional<Received> next =
        bench.parts.add({.topic = "b", .payload = "xy", .total = 2, .retained = kFresh});
    REQUIRE(next.has_value());
    CHECK(next->topic == "b");
    CHECK(next->payload == "xy");
}

TEST_CASE("whatever the pieces say, only complete messages come out, and nothing goes past the memory") {
    std::minstd_rand random(7);
    const auto below = [&](unsigned limit) { return static_cast<std::size_t>(random() % limit); };
    const std::string letters = "abcdefghijklmnopqrstuvwxyz";
    Bench bench;
    std::string expected;
    std::size_t total = 0;
    bool is_open = false;
    int complete = 0;
    for (int i = 0; i < 100'000; ++i) {
        const bool goes_on = is_open && below(4) != 0;
        const std::string piece = letters.substr(below(20), below(7));
        const std::size_t offset = goes_on ? expected.size() : below(13);
        const std::size_t said = goes_on ? total : below(13);
        const std::optional<Received> message =
            bench.parts.add({.topic = "t", .payload = piece, .offset = offset, .total = said, .retained = kFresh});
        if (offset == 0) {
            expected.clear();
            total = said;
            is_open = total <= bench.memory.size();
        }
        is_open = is_open && offset == expected.size() && expected.size() + piece.size() <= total;
        expected += is_open ? piece : "";
        REQUIRE(message.has_value() == (is_open && expected.size() == total));
        if (message.has_value()) {
            REQUIRE(message->payload == expected);
            is_open = false;
            ++complete;
        }
    }
    CHECK(complete > 1000);
}

}  // namespace
