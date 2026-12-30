// When a wake of the display has to wait for the boiler.
#include "ot3/board/open_answer.h"

#include <doctest/doctest.h>

using ot3::board::OpenAnswer;

TEST_CASE("an answer is due from the question until it comes, at most 1 s") {
    OpenAnswer answer;
    CHECK_FALSE(answer.is_due(0));
    answer.asked(5'000);
    CHECK(answer.is_due(5'000));
    CHECK(answer.is_due(5'999));
    CHECK_FALSE(answer.is_due(6'000));
    answer.answered(true);
    CHECK_FALSE(answer.is_due(5'100));
}

TEST_CASE("nothing to wait for if the question before stayed without an answer") {
    OpenAnswer answer;
    SUBCASE("the STM32 was silent") {
        answer.asked(1'000);
    }
    SUBCASE("the STM32 reported that the boiler was silent") {
        answer.asked(1'000);
        answer.answered(false);
    }
    answer.asked(3'000);
    CHECK_FALSE(answer.is_due(3'010));
    answer.answered(true);
    answer.asked(4'000);
    CHECK(answer.is_due(4'010));
}

TEST_CASE("over the wrap of the milliseconds") {
    OpenAnswer answer;
    answer.asked(0xFFFFFF00U);
    CHECK(answer.is_due(0x10U));
    CHECK_FALSE(answer.is_due(0x400U));
}
